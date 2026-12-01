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

#ifndef PROFANEDB_VAULT_STORAGE_H
#define PROFANEDB_VAULT_STORAGE_H

#include <optional>
#include <vector>

#include <profanedb/protobuf/storage.pb.h>

namespace profanedb {
namespace vault {

// Storage takes care of saving and retrieving the data from the actual DB
class Storage {
public:
    virtual ~Storage() = default;

    // All throw std::runtime_error when the underlying store fails
    
    // Store all messages or none, later ones overwrite earlier ones with the same key
    virtual void Store(const std::vector<protobuf::StorableMessage> & batch) = 0;
    
    // Deleting a key that is not stored is not an error
    virtual void Delete(const protobuf::Key & key) = 0;

    // std::nullopt when nothing is stored under key
    virtual std::optional<protobuf::StorableMessage> Retrieve(const protobuf::Key & key) const = 0;
};
}
}

#endif // PROFANEDB_VAULT_STORAGE_H


