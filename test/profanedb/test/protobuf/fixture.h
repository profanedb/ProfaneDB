#ifndef PROFANEDB_TEST_PROTOBUF_FIXTURE_H
#define PROFANEDB_TEST_PROTOBUF_FIXTURE_H

#include <boost/test/unit_test.hpp>

#include <profanedb/test/protobuf/schema/test.pb.h>
#include <profanedb/protobuf/storage.pb.h>

#include <profanedb/format/protobuf/marshaller.h>
#include <profanedb/vault/rocksdb/storage.h>
#include <profanedb/db.hpp>

using profanedb::format::protobuf::Loader;
using profanedb::format::Marshaller;
using ProtobufMarshaller = profanedb::format::protobuf::Marshaller;
using profanedb::vault::Storage;
using profanedb::protobuf::MessageTreeNode;
using profanedb::protobuf::Key;

using RocksStorage = profanedb::vault::rocksdb::Storage;

using google::protobuf::Message;

namespace fs = boost::filesystem;

struct Format
{
    // A fresh database for each test, removed afterwards
    const fs::path dbPath = fs::temp_directory_path() / fs::unique_path("profanedb-test-%%%%-%%%%");
    
    std::shared_ptr<Loader> loader;
    std::shared_ptr<ProtobufMarshaller> marshaller;
    std::shared_ptr<RocksStorage> storage;
    std::unique_ptr< profanedb::Db<Message> > db;
    
    Format()
    {
        rocksdb::Options rocksOptions;
        rocksOptions.create_if_missing = true;
        
        std::unique_ptr<rocksdb::DB> rocks;
        rocksdb::Status status = rocksdb::DB::Open(rocksOptions, dbPath.string(), &rocks);
        BOOST_REQUIRE_MESSAGE(status.ok(), status.ToString());
        
        this->storage = std::make_shared<RocksStorage>(std::move(rocks));
        
        this->loader = std::make_shared<Loader>(
            std::make_unique<Loader::RootSourceTree>(std::vector<fs::path>{
                PROTOBUF_PROTO_DIR, PROFANEDB_SRC_DIR}),
            std::make_unique<Loader::RootSourceTree>(std::vector<fs::path>{
                PROFANEDB_SRC_DIR "/../test/profanedb/test/protobuf/schema"}));
            
        this->marshaller = std::make_shared<ProtobufMarshaller>(storage, loader);
        this->db = std::make_unique< profanedb::Db<Message> >(storage, marshaller);
    }
    
    ~Format()
    {
        // RocksDB must be closed before its directory goes
        db.reset();
        marshaller.reset();
        storage.reset();
        fs::remove_all(dbPath);
    }
    
    // Put then Get must give back the same message
    void RoundTrip(const Message & message)
    {
        std::unique_ptr<Message> got = db->Get(db->Put(message));
        BOOST_REQUIRE(got);
        BOOST_TEST(got->DebugString() == message.DebugString());
    }
};

#endif // PROFANEDB_TEST_PROTOBUF_FIXTURE_H
