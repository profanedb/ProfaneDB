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

#ifndef PROFANEDB_DB_H
#define PROFANEDB_DB_H

#include <memory>
#include <vector>

#include <profanedb/protobuf/storage.pb.h>

#include <profanedb/format/marshaller.h>
#include <profanedb/vault/storage.h>

#include <boost/log/trivial.hpp>

namespace profanedb {

// Db should be the main interface when embedding ProfaneDB
template<typename Message>
class Db
{
public:
    Db(std::shared_ptr<vault::Storage> storage,
       std::shared_ptr< format::Marshaller<Message> > marshaller)
      : storage(storage)
      , marshaller(marshaller)
    {
    }

    // nullptr when nothing is stored under key
    std::unique_ptr<Message> Get(const protobuf::Key & key) const
    {
        BOOST_LOG_TRIVIAL(debug) << "Retrieving " << key.message_type();
        
        std::optional<protobuf::StorableMessage> stored = this->storage->Retrieve(key);
        if (!stored)
            return nullptr;
        
        return this->marshaller->Unmarshal(*stored);
    }
    
    // Returns the key message is stored under
    protobuf::Key Put(const Message & message)
    {
        BOOST_LOG_TRIVIAL(debug) << "Marshalling message for storage";
        const protobuf::MessageTreeNode messageTree = this->marshaller->Marshal(message);
        
        BOOST_LOG_TRIVIAL(debug) << "Storing " << messageTree.message().key().message_type();
        
        // One batch, so a failure can't leave children stored without their parent
        std::vector<protobuf::StorableMessage> batch;
        FlattenMessageTree(messageTree, batch);
        this->storage->Store(batch);
        
        return messageTree.message().key();
    }
    
    // Only the message under key goes: messages it references stay,
    // and references to it read back with just the key set
    void Delete(const protobuf::Key & key)
    {
        BOOST_LOG_TRIVIAL(debug) << "Deleting " << key.message_type();
        
        this->storage->Delete(key);
    }

protected:
    // Children before their parent, so the root wins if it also appears as a child
    static void FlattenMessageTree(
        const protobuf::MessageTreeNode & messageTree,
        std::vector<protobuf::StorableMessage> & batch)
    {
        for (const auto & child: messageTree.children())
            FlattenMessageTree(child, batch);
        
        batch.push_back(messageTree.message());
    }

private:
    std::shared_ptr<vault::Storage> storage;
    std::shared_ptr< format::Marshaller<Message> > marshaller;
};
}

#endif // PROFANEDB_DB_H
