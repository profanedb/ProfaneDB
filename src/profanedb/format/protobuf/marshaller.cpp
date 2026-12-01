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

#include <charconv>

#include <google/protobuf/io/coded_stream.h>
#include <google/protobuf/text_format.h>
#include <google/protobuf/io/zero_copy_stream_impl_lite.h>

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

// Nothing but the key is set: a reference to a stored message, not a new version of it
static bool IsKeyOnly(const Message & message)
{
    std::vector< const FieldDescriptor * > setFields;
    message.GetReflection()->ListFields(message, &setFields);
    
    return setFields.empty()
        || (setFields.size() == 1 && setFields[0] == Loader::KeyField(message.GetDescriptor()));
}

MessageTreeNode Marshaller::Marshal(const Message & message)
{
    BOOST_LOG_TRIVIAL(debug) << "Marshalling message " << message.GetTypeName();
    BOOST_LOG_TRIVIAL(trace) << std::endl << message.DebugString();
    
    MessageTreeNode messageTree;
    
    // The key comes from the descriptor: a key at its default value (0, "") is still a key
    const FieldDescriptor * keyField = Loader::KeyField(message.GetDescriptor());
    if (keyField == nullptr)
        throw std::invalid_argument(std::string(message.GetTypeName()) + " has no key field");
    
    *messageTree.mutable_message()->mutable_key() = this->FieldToKey(message, keyField);
    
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
        
        // Because of recursion, the caller eventually gets back the whole tree.
        // A key-only message must not overwrite the stored one it refers to.
        if (!IsKeyOnly(nested))
            *messageTree.add_children() = std::move(nestedMessageTree);
    });
    
    if (!messageTree.mutable_message()->mutable_payload()->PackFrom(*normalizedMessage))
        throw std::runtime_error("Could not serialize " + std::string(message.GetTypeName()));
    
    return messageTree;
}

std::unique_ptr<Message> Marshaller::Unmarshal(const StorableMessage & storable)
{
    std::set<std::string> path;
    return this->Unmarshal(storable, path);
}

std::unique_ptr<Message> Marshaller::Unmarshal(
    const StorableMessage & storable,
    std::set<std::string> & path)
{
    const std::string & type = storable.key().message_type();
    const std::string id = storable.key().SerializeAsString();
    
    // StorableMessage payload contains the serialized normalized message,
    // as previously stored into the DB
    std::unique_ptr<Message> normalizedMessage(
        this->loader->CreateMessage(Loader::NORMALIZED, type)->New());
    
    if (!storable.payload().UnpackTo(normalizedMessage.get()))
        throw std::runtime_error("Could not parse stored " + type);
    
    std::unique_ptr<Message> originalMessage(
        this->loader->CreateMessage(Loader::SCHEMA, type)->New());
    
    path.insert(id);
    
    // Every Key is a separate normalized message to be retrieved
    Copy(*normalizedMessage, originalMessage.get(), [this, &type, &path](const Message & key, Message * nested) {
        Key nestedKey;
        if (!nestedKey.ParseFromString(key.SerializeAsString()))
            throw std::runtime_error("Could not parse reference in " + type);
        
        // A cycle, or a message deleted since, reads back with only its key,
        // which Put treats as a reference again
        std::optional<StorableMessage> stored;
        if (path.count(nestedKey.SerializeAsString()) == 0)
            stored = this->storage->Retrieve(nestedKey);
        
        if (stored)
            // Both come from the schema pool, so CopyFrom is safe here
            nested->CopyFrom(*this->Unmarshal(*stored, path));
        else
            KeyToStub(nestedKey, nested);
    });
    
    path.erase(id);
    
    return originalMessage;
}

// The reverse of ValueToKey: set (or add, if repeated) one value of the key field
static void KeyToValue(
    const std::string & value,
    const FieldDescriptor * fd,
    Message * message)
{
    const Reflection * reflection = message->GetReflection();
    bool parsed = true;
    
    switch (fd->cpp_type()) {
        case FieldDescriptor::CPPTYPE_STRING:
            if (fd->is_repeated())
                reflection->AddString(message, fd, value);
            else
                reflection->SetString(message, fd, value);
            break;
        case FieldDescriptor::CPPTYPE_MESSAGE:
            parsed = (fd->is_repeated() ? reflection->AddMessage(message, fd)
                                        : reflection->MutableMessage(message, fd))->ParseFromString(value);
            break;
        default:
            // Numbers, enum numbers, and 1/0 for bool all read as text format
            parsed = google::protobuf::TextFormat::ParseFieldValueFromString(value, fd, message);
    }
    
    if (!parsed)
        throw std::runtime_error("Could not parse key value of " + std::string(fd->full_name()));
}

void Marshaller::KeyToStub(const Key & key, Message * stub)
{
    const FieldDescriptor * fd = stub->GetDescriptor()->FindFieldByName(key.field());
    if (fd == nullptr)
        throw std::runtime_error(key.message_type() + " has no key field " + key.field());
    
    if (!fd->is_repeated()) {
        KeyToValue(key.value(), fd, stub);
        return;
    }
    
    // Undo FieldToKey: every element starts with $, \ escapes the next character
    std::string element;
    bool escaped = false, started = false;
    for (char c: key.value()) {
        if (escaped) {
            element += c;
            escaped = false;
        } else if (c == '\\') {
            escaped = true;
        } else if (c == '$') {
            if (started)
                KeyToValue(element, fd, stub);
            element.clear();
            started = true;
        } else {
            element += c;
        }
    }
    if (started)
        KeyToValue(element, fd, stub);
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

// Shortest text that parses back to the same number, so 1e-07 and 2e-07 differ
template<typename T>
static std::string NumberToKey(T value)
{
    char buffer[32];
    return std::string(buffer, std::to_chars(buffer, buffer + sizeof buffer, value).ptr);
}

// Deterministic, so equal messages (with maps, for one) give equal keys
static std::string MessageToKey(const Message & message)
{
    std::string serialized;
    {
        google::protobuf::io::StringOutputStream stream(&serialized);
        google::protobuf::io::CodedOutputStream coded(&stream);
        coded.SetSerializationDeterministic(true);
        if (!message.SerializeToCodedStream(&coded))
            throw std::runtime_error("Could not serialize key " + std::string(message.GetTypeName()));
    }
    return serialized;
}

// A single value of the key field, `index` is ignored if the field is not repeated
static std::string ValueToKey(
    const Message & message,
    const FieldDescriptor * fd,
    int index)
{
    const Reflection * reflection = message.GetReflection();
    const bool repeated = fd->is_repeated();
    
    switch (fd->cpp_type()) {
        #define HANDLE_TYPE(CPPTYPE, METHOD)                                         \
        case FieldDescriptor::CPPTYPE_##CPPTYPE:                                     \
            return NumberToKey(repeated                                              \
                ? reflection->GetRepeated##METHOD(message, fd, index)                \
                : reflection->Get##METHOD(message, fd));
            
            HANDLE_TYPE(INT32 , Int32    );
            HANDLE_TYPE(INT64 , Int64    );
            HANDLE_TYPE(UINT32, UInt32   );
            HANDLE_TYPE(UINT64, UInt64   );
            HANDLE_TYPE(DOUBLE, Double   );
            HANDLE_TYPE(FLOAT , Float    );
            // By number, not declaration index, so reordering an enum keeps its keys
            HANDLE_TYPE(ENUM  , EnumValue);
            #undef HANDLE_TYPE
            
        case FieldDescriptor::CPPTYPE_BOOL:
            return (repeated ? reflection->GetRepeatedBool(message, fd, index)
                             : reflection->GetBool(message, fd)) ? "1" : "0";
        case FieldDescriptor::CPPTYPE_STRING:
            return repeated ? reflection->GetRepeatedString(message, fd, index)
                            : reflection->GetString(message, fd);
        case FieldDescriptor::CPPTYPE_MESSAGE:
            return MessageToKey(repeated ? reflection->GetRepeatedMessage(message, fd, index)
                                         : reflection->GetMessage(message, fd));
    }
    
    throw std::logic_error("Unknown type of " + std::string(fd->full_name()));
}

Key Marshaller::FieldToKey(
    const Message & message,
    const FieldDescriptor * fd)
{
    Key key;
    key.set_message_type(std::string(message.GetTypeName()));
    key.set_field(std::string(fd->name()));
    
    if (!fd->is_repeated()) {
        key.set_value(ValueToKey(message, fd, 0));
        return key;
    }
    
    // Each element is prefixed with $, and any $ or \ within it is escaped with \,
    // so ["x$y"] and ["x", "y"] differ, while numeric keys keep their old format
    std::string value;
    for (int i = 0; i < message.GetReflection()->FieldSize(message, fd); i++) {
        value += '$';
        for (char c: ValueToKey(message, fd, i)) {
            if (c == '$' || c == '\\')
                value += '\\';
            value += c;
        }
    }
    key.set_value(value);
    
    return key;
}

}
}
}
