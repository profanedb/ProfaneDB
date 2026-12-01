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

#ifndef PROFANEDB_FORMAT_PROTOBUF_LOADER_H
#define PROFANEDB_FORMAT_PROTOBUF_LOADER_H

#include <profanedb/protobuf/options.pb.h>
#include <profanedb/protobuf/storage.pb.h>

#include <google/protobuf/io/zero_copy_stream.h>
#include <google/protobuf/compiler/importer.h>
#include <google/protobuf/descriptor.h>
#include <google/protobuf/dynamic_message.h>

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>

namespace profanedb {
namespace format {
namespace protobuf {

// Loader is a utility class to populate a schemaPool and normalizedPool
// which profanedb::format::protobuf::Marshaller requires
class Loader
{
public:
    // RootSourceTree is a utility class that creates a DiskSourceTree,
    // mapping all the paths provided to the root ("/") path for easier import.
    // Paths are available for Loader to populate its Pool;
    class RootSourceTree : public google::protobuf::compiler::DiskSourceTree {
        friend class Loader;
        
    public:
        RootSourceTree(std::vector<boost::filesystem::path> paths);
        
    private:
        std::vector<boost::filesystem::path> paths;
    };
    
    // include has the import directories
    // ("/usr/include/[google/protobuf/*.proto]", "src/[profanedb/protobuf/*.proto]")
    // schema the user proto files, with ProfaneDB options set
    Loader(
        std::unique_ptr<RootSourceTree> include,
        std::unique_ptr<RootSourceTree> schema);

    enum PoolType {
      SCHEMA,
      NORMALIZED
    };

    // Get either Schema or Normalized pool
    const google::protobuf::DescriptorPool & GetPool(PoolType poolType) const;

    // Retrieve a Descriptor either from Schema or Normalized pool
    const google::protobuf::Descriptor * GetDescriptor(
        PoolType poolType,
        std::string typeName) const;

    // Create a prototype Message from defined pool
    // (Should use `CreateMessage()->New() to get an empty Message from the prototype)
    const google::protobuf::Message * CreateMessage(PoolType poolType, std::string typeName);
    
    // The field with the key option set, nullptr if the message is not keyable.
    // Throws std::invalid_argument if more than one field is a key.
    static const google::protobuf::FieldDescriptor * KeyField(
        const google::protobuf::Descriptor * descriptor);
    
private:
    // Copy a FileDescriptor from the schemaPool into `normalized`,
    // with fields of keyable message types turned into profanedb.protobuf.Key,
    // ready to be put in the normalizedDescriptorDb
    void NormalizeFile(
        const google::protobuf::FileDescriptor * fileDescriptor,
        google::protobuf::FileDescriptorProto * normalized) const;
    
    // Normalize a Descriptor and its nested messages, in place
    void NormalizeDescriptor(
        const google::protobuf::Descriptor * descriptor,
        google::protobuf::DescriptorProto * normalized) const;
    
    class BoostLogErrorCollector
        : public google::protobuf::DescriptorPool::ErrorCollector {
      void RecordError(absl::string_view filename,
                       absl::string_view element_name,
                       const google::protobuf::Message * descriptor,
                       google::protobuf::DescriptorPool::ErrorCollector::ErrorLocation location,
                       absl::string_view message) override;

      void RecordWarning(absl::string_view filename,
                         absl::string_view element_name,
                         const google::protobuf::Message * descriptor,
                         google::protobuf::DescriptorPool::ErrorCollector::ErrorLocation location,
                         absl::string_view message) override;
    };
    BoostLogErrorCollector errorCollector;

    std::unique_ptr<RootSourceTree> includeSourceTree;
    std::unique_ptr<RootSourceTree> schemaSourceTree;
    
    google::protobuf::compiler::SourceTreeDescriptorDatabase includeDb;
    google::protobuf::compiler::SourceTreeDescriptorDatabase schemaDb;
    
    google::protobuf::SimpleDescriptorDatabase normalizedDescriptorDb;
    
    google::protobuf::MergedDescriptorDatabase schemaMergedDb;
    google::protobuf::MergedDescriptorDatabase normalizedMergedDb;
    
    // schemaPool keeps track of the original messages
    google::protobuf::DescriptorPool schemaPool;
    
    // For each keyable message in schema, there is a normalized version
    // which has Key in place of nested keyable messages
    google::protobuf::DescriptorPool normalizedPool;

    // The message factory is used to create new messages from the pools
    google::protobuf::DynamicMessageFactory messageFactory;
};
}
}
}

#endif // PROFANEDB_FORMAT_PROTOBUF_LOADER_H
