/*
 * ProfaneDB - A Protocol Buffers database.
 * Copyright (C) 2017  "Giorgio Azzinnaro" <giorgio.azzinnaro@gmail.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "marshaller.h"

using google::protobuf::Message;
using google::protobuf::Descriptor;
using google::protobuf::DescriptorPool;
using google::protobuf::FieldDescriptor;
using google::protobuf::Reflection;

using profanedb::vault::Storage;

using profanedb::protobuf::MessageTreeNode;
using profanedb::protobuf::StorableMessage;
using profanedb::protobuf::Key;

namespace profanedb {
namespace format {
namespace protobuf {

Marshaller::Marshaller(
    std::shared_ptr<Storage> storage,
    std::shared_ptr<Loader> loader)
  : loader(loader)
  , storage(storage)
{
}

// The normalized and schema pools each load their own storage.proto,
// so Key descriptors can only be compared by name
static bool IsKey(const Descriptor * descriptor)
{
    return descriptor->full_name() == Key::descriptor()->full_name();
}

MessageTreeNode Marshaller::Marshal(const Message & message)
{
    BOOST_LOG_TRIVIAL(debug) << "Marshalling message " << message.GetTypeName();
    BOOST_LOG_TRIVIAL(trace) << std::endl << message.DebugString();
    
    MessageTreeNode messageTree;
    
    // Only fields which are set in the message are processed
    std::vector< const FieldDescriptor * > setFields;
    message.GetReflection()->ListFields(message, &setFields);
    
    for (const auto field: setFields) {
        if (field->options().GetExtension(profanedb::protobuf::options).key()) {
            *messageTree.mutable_message()->mutable_key() = this->FieldToKey(message, field);
        }
    }
    
    // The normalized message will be filled with data coming from input message,
    // replacing references to other objects with their keys.
    std::unique_ptr<Message> normalizedMessage(
        this->loader->CreateMessage(Loader::NORMALIZED,
                                    std::string(message.GetTypeName()))->New());
    
    Copy(message, normalizedMessage.get(), [&](const Message & nested, Message * key) {
        MessageTreeNode nestedMessageTree = this->Marshal(nested);
        
        // `key` is the normalized pool's Key, not the generated one: go through the wire format
        if (!key->ParseFromString(nestedMessageTree.message().key().SerializeAsString()))
            throw std::runtime_error("Could not set key of " + nestedMessageTree.message().key().message_type());
        
        // Because of recursion, the caller eventually gets back the whole tree
        *messageTree.add_children() = std::move(nestedMessageTree);
    });
    
    if (!messageTree.mutable_message()->mutable_payload()->PackFrom(*normalizedMessage))
        throw std::runtime_error("Could not serialize " + std::string(message.GetTypeName()));
    
    return messageTree;
}

std::unique_ptr<Message> Marshaller::Unmarshal(const StorableMessage & storable)
{
    const std::string & type = storable.key().message_type();
    
    // StorableMessage payload contains the serialized normalized message,
    // as previously stored into the DB
    std::unique_ptr<Message> normalizedMessage(
        this->loader->CreateMessage(Loader::NORMALIZED, type)->New());
    
    if (!storable.payload().UnpackTo(normalizedMessage.get()))
        throw std::runtime_error("Could not parse stored " + type);
    
    std::unique_ptr<Message> originalMessage(
        this->loader->CreateMessage(Loader::SCHEMA, type)->New());
    
    // Every Key is a separate normalized message to be retrieved
    Copy(*normalizedMessage, originalMessage.get(), [this, &type](const Message & key, Message * nested) {
        Key nestedKey;
        if (!nestedKey.ParseFromString(key.SerializeAsString()))
            throw std::runtime_error("Could not parse reference in " + type);
        
        std::optional<StorableMessage> stored = this->storage->Retrieve(nestedKey);
        if (!stored)
            throw std::runtime_error(type + " references a missing " + nestedKey.message_type());
        
        // Both come from the schema pool, so CopyFrom is safe here
        nested->CopyFrom(*this->Unmarshal(*stored));
    });
    
    return originalMessage;
}

void Marshaller::Copy(
    const Message & from,
    Message * to,
    const ReferenceHandler & reference)
{
    const Reflection * fromReflection = from.GetReflection();
    const Reflection * toReflection = to->GetReflection();
    
    std::vector< const FieldDescriptor * > setFields;
    fromReflection->ListFields(from, &setFields);
    
    for (const auto fromField: setFields) {
        // By number, not index: generated classes passed in by an application
        // need not declare fields in the same order as the .proto files on disk
        const FieldDescriptor * toField = to->GetDescriptor()->FindFieldByNumber(fromField->number());
        
        if (toField == nullptr
            || toField->cpp_type() != fromField->cpp_type()
            || toField->is_repeated() != fromField->is_repeated())
            throw std::runtime_error(std::string(fromField->full_name())
                                     + " has no matching field in " + std::string(to->GetTypeName()));
        
        if (fromField->cpp_type() != FieldDescriptor::CPPTYPE_MESSAGE) {
            CopyScalar(from, fromField, to, toField);
            continue;
        }
        
        bool isReference = IsKey(fromField->message_type()) != IsKey(toField->message_type());
        int count = fromField->is_repeated() ? fromReflection->FieldSize(from, fromField) : 1;
        
        for (int i = 0; i < count; i++) {
            const Message & fromNested = fromField->is_repeated()
                ? fromReflection->GetRepeatedMessage(from, fromField, i)
                : fromReflection->GetMessage(from, fromField);
            Message * toNested = fromField->is_repeated()
                ? toReflection->AddMessage(to, toField)
                : toReflection->MutableMessage(to, toField);
            
            if (isReference)
                reference(fromNested, toNested);
            else
                Copy(fromNested, toNested, reference);
        }
    }
}

void Marshaller::CopyScalar(
    const Message & from,
    const FieldDescriptor * fromField,
    Message * to,
    const FieldDescriptor * toField)
{
    const Reflection * fromReflection = from.GetReflection();
    const Reflection * toReflection = to->GetReflection();
    
    // Enums are copied by number, SetEnum would abort on a value from another pool
    if (fromField->is_repeated()) {
        for (int y = 0; y < fromReflection->FieldSize(from, fromField); y++) {
            switch (fromField->cpp_type()) {
                #define HANDLE_TYPE(CPPTYPE, METHOD)                          \
                case FieldDescriptor::CPPTYPE_##CPPTYPE:                      \
                    toReflection->Add##METHOD(to, toField,                    \
                    fromReflection->GetRepeated##METHOD(from, fromField, y)); \
                    break;
                    
                    HANDLE_TYPE(INT32 , Int32    );
                    HANDLE_TYPE(INT64 , Int64    );
                    HANDLE_TYPE(UINT32, UInt32   );
                    HANDLE_TYPE(UINT64, UInt64   );
                    HANDLE_TYPE(DOUBLE, Double   );
                    HANDLE_TYPE(FLOAT , Float    );
                    HANDLE_TYPE(BOOL  , Bool     );
                    HANDLE_TYPE(STRING, String   );
                    HANDLE_TYPE(ENUM  , EnumValue);
                    #undef HANDLE_TYPE
                    
                case FieldDescriptor::CPPTYPE_MESSAGE:
                    break;
            }
        }
    } else {
        switch (fromField->cpp_type()) {
            #define HANDLE_TYPE(CPPTYPE, METHOD)               \
            case FieldDescriptor::CPPTYPE_##CPPTYPE:           \
                toReflection->Set##METHOD(to, toField,         \
                fromReflection->Get##METHOD(from, fromField)); \
                break;
                
                HANDLE_TYPE(INT32 , Int32    );
                HANDLE_TYPE(INT64 , Int64    );
                HANDLE_TYPE(UINT32, UInt32   );
                HANDLE_TYPE(UINT64, UInt64   );
                HANDLE_TYPE(DOUBLE, Double   );
                HANDLE_TYPE(FLOAT , Float    );
                HANDLE_TYPE(BOOL  , Bool     );
                HANDLE_TYPE(STRING, String   );
                HANDLE_TYPE(ENUM  , EnumValue);
                #undef HANDLE_TYPE
                
            case FieldDescriptor::CPPTYPE_MESSAGE:
                break;
        }
    }
}

// TODO Should serialize differently... int(123) shouldn't become string("123")
Key Marshaller::FieldToKey(
    const Message & message,
    const FieldDescriptor * fd)
{
    Key key;
    *key.mutable_message_type() = message.GetTypeName();
    *key.mutable_field() = fd->name();
    
    const Reflection * reflection = message.GetReflection();
    
// TODO If concatenating strings, and they contain the separator, it might mess up,
// we need something much more stable than this
#define REP_SEP "$"
    if (fd->is_repeated()) {
        for (int y = 0; y < reflection->FieldSize(message, fd);  y++) {
            switch (fd->cpp_type()) {
                #define HANDLE_TYPE(CPPTYPE,  METHOD)                                                              \
                case FieldDescriptor::CPPTYPE_##CPPTYPE:                                                           \
                    *key.mutable_value() += REP_SEP + std::to_string(reflection->GetRepeated##METHOD(message, fd, y)); \
                    break;
                    
                    HANDLE_TYPE(INT32 , Int32 );
                    HANDLE_TYPE(INT64 , Int64 );
                    HANDLE_TYPE(UINT32, UInt32);
                    HANDLE_TYPE(UINT64, UInt64);
                    HANDLE_TYPE(DOUBLE, Double);
                    HANDLE_TYPE(FLOAT , Float );
                    HANDLE_TYPE(BOOL  , Bool  );
                    #undef HANDLE_TYPE
                    
                case FieldDescriptor::CPPTYPE_ENUM:
                    *key.mutable_value() += REP_SEP + std::to_string(reflection->GetRepeatedEnum(message, fd, y)->index());
                    break;
                case FieldDescriptor::CPPTYPE_STRING:
                    *key.mutable_value() += REP_SEP + reflection->GetRepeatedString(message, fd, y);
                    break;
                case FieldDescriptor::CPPTYPE_MESSAGE:
                    *key.mutable_value() += REP_SEP + reflection->GetRepeatedMessage(message, fd, y).SerializeAsString();
                    break;
            }
        }
    } else {
        switch (fd->cpp_type()) {
            #define HANDLE_TYPE(CPPTYPE, METHOD)                                             \
            case FieldDescriptor::CPPTYPE_##CPPTYPE:                                         \
                *key.mutable_value() = std::to_string(reflection->Get##METHOD(message, fd)); \
                break;
                
                HANDLE_TYPE(INT32 , Int32 );
                HANDLE_TYPE(INT64 , Int64 );
                HANDLE_TYPE(UINT32, UInt32);
                HANDLE_TYPE(UINT64, UInt64);
                HANDLE_TYPE(DOUBLE, Double);
                HANDLE_TYPE(FLOAT , Float );
                HANDLE_TYPE(BOOL  , Bool  );
                #undef HANDLE_TYPE
                
            case FieldDescriptor::CPPTYPE_ENUM:
                *key.mutable_value() = std::to_string(reflection->GetEnum(message, fd)->index());
                break;
            case FieldDescriptor::CPPTYPE_STRING:
                *key.mutable_value() = reflection->GetString(message, fd);
                break;
            case FieldDescriptor::CPPTYPE_MESSAGE:
                *key.mutable_value() = reflection->GetMessage(message, fd).SerializeAsString();
                break;
        }
    }
    
    return key;
}

}
}
}
