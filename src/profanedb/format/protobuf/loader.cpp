/*
 * <one line to give the program's name and a brief idea of what it does.>
 * Copyright (C) 2017  <copyright holder> <email>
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

#include "loader.h"

#include <algorithm>
#include <set>

using boost::filesystem::path;
using boost::filesystem::recursive_directory_iterator;
using boost::filesystem::directory_options;

using google::protobuf::compiler::SourceTreeDescriptorDatabase;
using google::protobuf::FileDescriptor;
using google::protobuf::FileDescriptorProto;
using google::protobuf::Descriptor;
using google::protobuf::DescriptorProto;
using google::protobuf::FieldDescriptor;
using google::protobuf::DescriptorPool;
using google::protobuf::Message;

using profanedb::protobuf::Key;

namespace profanedb {
namespace format {
namespace protobuf {

Loader::RootSourceTree::RootSourceTree(std::vector<path> paths)
  : paths(paths)
{
    if (paths.size() == 0)
        throw std::runtime_error("Mapping is empty");
    
    for (const auto & path: paths) {
        if (!boost::filesystem::is_directory(path))
            throw std::runtime_error(path.string() + " is not a directory");

        this->MapPath("", path.string());
        
        BOOST_LOG_TRIVIAL(debug) << "Mapping " << path.string();
    }
}

Loader::Loader(
    std::unique_ptr<RootSourceTree> include,
    std::unique_ptr<RootSourceTree> schema)
  : includeSourceTree(std::move(include))
  , schemaSourceTree(std::move(schema))
  , includeDb(includeSourceTree.get())
  , schemaDb(schemaSourceTree.get())
  , schemaMergedDb(&includeDb, &schemaDb)
  , normalizedMergedDb(&includeDb, &normalizedDescriptorDb)
  , schemaPool(&schemaMergedDb, &errorCollector)
  , normalizedPool(&normalizedMergedDb, &errorCollector)
{
    std::vector<std::string> normalizedFiles;

    // A directory reached again, through a symlink loop or a second link to it,
    // would load its files again under another name, and fail on duplicate definitions
    std::set<path> visited;

    // Just in case schema is defined in more than one place
    for (const auto & path: schemaSourceTree->paths) {
        if (!visited.insert(boost::filesystem::canonical(path)).second)
            continue;

        BOOST_LOG_TRIVIAL(debug) << "Loading schema at " << path.string();

        // Iterate through all files in that mapped path
        for (recursive_directory_iterator file(path, directory_options::follow_directory_symlink), end;
             file != end; ++file) {

            if (boost::filesystem::is_directory(file->path())) {
                if (!visited.insert(boost::filesystem::canonical(file->path())).second)
                    file.disable_recursion_pending();
                continue;
            }

            // Only consider files ending in .proto
            if (file->path().extension() != ".proto")
                continue;

            // Its path for Protobuf must be relative to the mapping
            const FileDescriptor * fileDescriptor
                = schemaPool.FindFileByName(file->path().lexically_relative(path).string());

            if (fileDescriptor == nullptr)
                throw std::runtime_error("Could not load " + file->path().string());
            
            // Nested keyable messages are replaced with their Key
            FileDescriptorProto normalizedProto;
            this->NormalizeFile(fileDescriptor, &normalizedProto);
            
            BOOST_LOG_TRIVIAL(debug) << "Adding normalized proto " << normalizedProto.name();
            BOOST_LOG_TRIVIAL(trace) << std::endl << normalizedProto.DebugString();
            
            if (!normalizedDescriptorDb.Add(normalizedProto))
                throw std::runtime_error("Could not normalize " + file->path().string());

            normalizedFiles.push_back(normalizedProto.name());
        }
    }

    // Build the normalized pool now, once every file is added, as they may import each other.
    // Built lazily, requests would read includeDb from several threads,
    // and SourceTreeDescriptorDatabase is not thread-safe when two pools share it
    for (const auto & name: normalizedFiles)
        if (normalizedPool.FindFileByName(name) == nullptr)
            throw std::runtime_error("Could not normalize " + name);
}

void Loader::NormalizeFile(
    const FileDescriptor * fileDescriptor,
    FileDescriptorProto * normalized) const
{
    BOOST_LOG_TRIVIAL(debug) << "Parsing file " << fileDescriptor->name();

    fileDescriptor->CopyTo(normalized);
    
    // storage.proto dependency must be added, unless already there,
    // as profanedb.protobuf.Key is used in normalized messages
    const std::string storageProto = "profanedb/protobuf/storage.proto";
    if (std::find(normalized->dependency().begin(), normalized->dependency().end(), storageProto)
        == normalized->dependency().end())
        normalized->add_dependency(storageProto);
    
    for (int i = 0; i < fileDescriptor->message_type_count(); i++)
        this->NormalizeDescriptor(fileDescriptor->message_type(i), normalized->mutable_message_type(i));
}

void Loader::NormalizeDescriptor(
    const Descriptor * descriptor,
    DescriptorProto * normalized) const
{
    BOOST_LOG_TRIVIAL(debug) << "Parsing descriptor " << descriptor->full_name();
    
    // Throws if the message has more than one key
    KeyField(descriptor);
    
    // Recurse for all messages DEFINED within this message
    for (int j = 0; j < descriptor->nested_type_count(); j++)
        this->NormalizeDescriptor(descriptor->nested_type(j), normalized->mutable_nested_type(j));
        
    // Now the actual Descriptor normalization
    for (int k = 0; k < descriptor->field_count(); k++) {
        const FieldDescriptor * field = descriptor->field(k);
        
        // NULL if not a message
        const Descriptor * nestedMessage = field->message_type();
        
        // A field of a keyable message type becomes a Key in the normalized descriptor
        if (nestedMessage != nullptr && KeyField(nestedMessage) != nullptr) {
            normalized->mutable_field(k)->set_type_name(Key::descriptor()->full_name());
            
            BOOST_LOG_TRIVIAL(trace) << "Message " << descriptor->name()
                                     << " has keyable nested message " << field->name()
                                     << " of type " << nestedMessage->name();
        }
    }
}

const FieldDescriptor * Loader::KeyField(const Descriptor * descriptor)
{
    const FieldDescriptor * key = nullptr;
    
    for (int i = 0; i < descriptor->field_count(); i++) {
        if (!descriptor->field(i)->options().GetExtension(profanedb::protobuf::options).key())
            continue;
        
        if (key != nullptr)
            throw std::invalid_argument(std::string(descriptor->full_name()) + " has more than one key field");

        // Reflection iterates a map in no particular order, so equal maps could give different keys
        if (descriptor->field(i)->is_map())
            throw std::invalid_argument(std::string(descriptor->field(i)->full_name()) + " is a map, which cannot be a key");

        key = descriptor->field(i);
    }
    
    return key;
}

const DescriptorPool & Loader::GetPool(PoolType poolType) const
{
    return (poolType == SCHEMA) ? this->schemaPool : this->normalizedPool;
}

const Descriptor * Loader::GetDescriptor(PoolType poolType, std::string typeName) const
{
    BOOST_LOG_TRIVIAL(debug) << "Getting descriptor "
                             << typeName
                             << " from "
                             << ((poolType == SCHEMA)
                                ? "SCHEMA"
                                : "NORMALIZED")
                             << " pool";

    const Descriptor * descriptor = this->GetPool(poolType).FindMessageTypeByName(typeName);

    if (descriptor == NULL)
        throw std::invalid_argument(typeName + " doesn't exist");

    BOOST_LOG_TRIVIAL(trace) << std::endl << descriptor->DebugString();

    return descriptor;
}

const Message * Loader::CreateMessage(PoolType poolType, std::string typeName)
{
    BOOST_LOG_TRIVIAL(debug) << "Creating message " << typeName;

    return this->messageFactory.GetPrototype(
          this->GetDescriptor(poolType, typeName));
}

void Loader::BoostLogErrorCollector::RecordError(
    absl::string_view filename,
    absl::string_view element_name,
    const Message * descriptor,
    DescriptorPool::ErrorCollector::ErrorLocation location,
    absl::string_view message)
{
    BOOST_LOG_TRIVIAL(error) << message;
}

void Loader::BoostLogErrorCollector::RecordWarning(
    absl::string_view filename,
    absl::string_view element_name,
    const Message * descriptor,
    DescriptorPool::ErrorCollector::ErrorLocation location,
    absl::string_view message)
{
    BOOST_LOG_TRIVIAL(warning) << message;
}

}
}
}
