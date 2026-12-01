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

#include "server.h"

using profanedb::format::protobuf::Loader;
using profanedb::format::Marshaller;
using ProtobufMarshaller = profanedb::format::protobuf::Marshaller;
using profanedb::vault::Storage;
using RocksStorage = profanedb::vault::rocksdb::Storage;
using profanedb::server::Config;

using profanedb::protobuf::GetReq;
using profanedb::protobuf::GetResp;
using profanedb::protobuf::PutReq;
using profanedb::protobuf::PutResp;
using profanedb::protobuf::DelReq;
using profanedb::protobuf::DelResp;

using google::protobuf::Message;

using grpc::ServerBuilder;
using grpc::ServerContext;
using grpc::Status;

using boost::program_options::variables_map;

namespace profanedb {
namespace server {

Server::Server(const Config & config)
  : config(config)
{
    boost::log::core::get()->set_filter(
        boost::log::trivial::severity >= config.LogLevel()
    );
    
    std::unique_ptr<rocksdb::DB> rocks;
    rocksdb::Status status = rocksdb::DB::Open(config.RocksOptions(), config.RocksPath().string(), &rocks);
    if (!status.ok())
        throw std::runtime_error("Could not open RocksDB: " + status.ToString());
    
    auto storage = std::make_shared<RocksStorage>(std::move(rocks));
    
    auto loader = std::make_shared<Loader>(
        std::make_unique<Loader::RootSourceTree>(config.IncludePath()),
        std::make_unique<Loader::RootSourceTree>(config.SchemaPath()));
    
    auto marshaller = std::make_shared<ProtobufMarshaller>(storage, loader);
    
    service = std::make_unique<DbServiceImpl>(storage, marshaller, loader);
}

Server::~Server()
{
    if (server)
        server->Shutdown();
}

void Server::Run()
{
    std::string address = config.Listen();

    ServerBuilder builder;
    
    builder.AddListeningPort(address, grpc::InsecureServerCredentials());
    builder.RegisterService(service.get());

    // gRPC defaults to SO_REUSEPORT, which lets a second server share the port silently
    builder.AddChannelArgument(GRPC_ARG_ALLOW_REUSEPORT, 0);
    
    server = builder.BuildAndStart();
    if (!server)
        throw std::runtime_error("Could not listen on " + address);
    
    BOOST_LOG_TRIVIAL(info) << "Server listening on " << address << std::endl;
    
    HandleRpcs();
}

void Server::HandleRpcs()
{
    server->Wait();
}

Server::DbServiceImpl::DbServiceImpl(
    std::shared_ptr<RocksStorage> storage,
    std::shared_ptr<ProtobufMarshaller> marshaller,
    std::shared_ptr<Loader> loader)
  : rocksdbStorage(storage)
  , protobufMarshaller(marshaller)
  , profane(std::make_unique< profanedb::Db<Message> >(storage, marshaller))
  , loader(loader)
{
}

// Map exceptions to status codes, rather than gRPC's catch-all UNKNOWN
template<typename Handler>
static Status Handle(Handler handler)
{
    try {
        return handler();
    } catch (const std::invalid_argument & e) {
        return Status(grpc::StatusCode::INVALID_ARGUMENT, e.what());
    } catch (const std::exception & e) {
        BOOST_LOG_TRIVIAL(error) << e.what();
        return Status(grpc::StatusCode::INTERNAL, e.what());
    }
}

Status Server::DbServiceImpl::Get(ServerContext * context, const GetReq * request, GetResp * response)
{
    BOOST_LOG_TRIVIAL(debug) << "GET request from " << context->peer();
    
    return Handle([&]() -> Status {
        // Throws std::invalid_argument for a type not in the schema
        this->loader->GetDescriptor(Loader::SCHEMA, request->key().message_type());
        
        std::unique_ptr<Message> message = this->profane->Get(request->key());
        if (!message)
            return Status(grpc::StatusCode::NOT_FOUND, request->key().message_type() + " not found");
        
        if (!response->mutable_message()->PackFrom(*message))
            return Status(grpc::StatusCode::INTERNAL, "Could not serialize " + request->key().message_type());
        
        return Status::OK;
    });
}

Status Server::DbServiceImpl::Put(ServerContext * context, const PutReq * request, PutResp * response)
{
    BOOST_LOG_TRIVIAL(debug) << "PUT request from " << context->peer();
    
    return Handle([&]() -> Status {
        // Because the incoming request brings a google::protobuf::Any message,
        // we must dynamically create the actual message according to its type
        // (which comes with `type.googleapis.com/` prepended)
        const std::string & type = request->serializable().type_url();
        std::unique_ptr<Message> unpackedMessage(
          this->loader
              ->CreateMessage(Loader::SCHEMA, type.substr(type.rfind('/')+1, std::string::npos))
              ->New());
        
        if (!request->serializable().UnpackTo(unpackedMessage.get()))
            return Status(grpc::StatusCode::INVALID_ARGUMENT, "Could not parse " + type);
        
        *response->mutable_key() = this->profane->Put(*unpackedMessage);
        
        return Status::OK;
    });
}

Status Server::DbServiceImpl::Delete(ServerContext * context, const DelReq * request, DelResp * response)
{
    BOOST_LOG_TRIVIAL(debug) << "DELETE request from " << context->peer();
    
    return Handle([&]() -> Status {
        // Throws std::invalid_argument for a type not in the schema
        this->loader->GetDescriptor(Loader::SCHEMA, request->key().message_type());
        
        this->profane->Delete(request->key());
        
        return Status::OK;
    });
}

}
}
