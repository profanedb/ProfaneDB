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

#include "storage.h"

#include <rocksdb/write_batch.h>

using profanedb::protobuf::StorableMessage;
using profanedb::protobuf::Key;

namespace profanedb {
namespace vault {
namespace rocksdb {

Storage::Storage(std::unique_ptr<::rocksdb::DB> rocksDb)
  : rocksDb(std::move(rocksDb))
{
}

void Storage::Store(const std::vector<StorableMessage> & batch)
{
    ::rocksdb::WriteBatch writeBatch;
    
    for (const auto & storable: batch) {
        // Type is actually duplicated, as it is there in key as well,
        // if needed storage space could be reduced by storing only the payload part of Any
        std::string serializedPayload;
        if (!storable.payload().SerializeToString(&serializedPayload))
            throw std::runtime_error("Could not serialize " + storable.key().message_type());
        
        ::rocksdb::Status status = writeBatch.Put(storable.key().SerializeAsString(), serializedPayload);
        if (!status.ok())
            throw std::runtime_error(status.ToString());
    }
    
    ::rocksdb::Status status = this->rocksDb->Write(::rocksdb::WriteOptions(), &writeBatch);
    if (!status.ok())
        throw std::runtime_error(status.ToString());
}

void Storage::Delete(const Key & key)
{
    ::rocksdb::Status status = this->rocksDb->Delete(::rocksdb::WriteOptions(), key.SerializeAsString());
    if (!status.ok())
        throw std::runtime_error(status.ToString());
}

std::optional<StorableMessage> Storage::Retrieve(const Key & key) const
{
    std::string serializedPayload;
    
    ::rocksdb::Status status = this->rocksDb->Get(::rocksdb::ReadOptions(),
                                                  key.SerializeAsString(),
                                                  &serializedPayload);
    if (status.IsNotFound())
        return std::nullopt;
    if (!status.ok())
        throw std::runtime_error(status.ToString());
    
    StorableMessage stored;
    *stored.mutable_key() = key;
    if (!stored.mutable_payload()->ParseFromString(serializedPayload))
        throw std::runtime_error("Could not parse stored " + key.message_type());
    
    return stored;
}

}
}
}
