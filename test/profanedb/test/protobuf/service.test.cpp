#define BOOST_TEST_MODULE Service
#include <boost/test/included/unit_test.hpp>

#include "fixture.h"

#include <profanedb/server/server.h>

using profanedb::protobuf::GetReq;
using profanedb::protobuf::GetResp;
using profanedb::protobuf::PutReq;
using profanedb::protobuf::PutResp;
using profanedb::protobuf::DelReq;
using profanedb::protobuf::DelResp;

// The gRPC service on an in-process channel, over a fresh database
struct Service : Format
{
    profanedb::server::Server::DbServiceImpl service;
    std::unique_ptr<grpc::Server> server;
    std::unique_ptr<profanedb::protobuf::Db::Stub> stub;
    
    Service()
      : service(storage, marshaller, loader)
    {
        grpc::ServerBuilder builder;
        builder.RegisterService(&service);
        server = builder.BuildAndStart();
        BOOST_REQUIRE(server);
        stub = profanedb::protobuf::Db::NewStub(server->InProcessChannel(grpc::ChannelArguments()));
    }
    
    ~Service()
    {
        server->Shutdown();
    }
    
    grpc::Status Put(const Message & message, Key * key = nullptr)
    {
        PutReq request;
        BOOST_REQUIRE(request.mutable_serializable()->PackFrom(message));
        PutResp response;
        grpc::ClientContext context;
        grpc::Status status = stub->Put(&context, request, &response);
        if (key != nullptr)
            *key = response.key();
        return status;
    }
    
    grpc::Status Get(const Key & key, Message * message)
    {
        GetReq request;
        *request.mutable_key() = key;
        GetResp response;
        grpc::ClientContext context;
        grpc::Status status = stub->Get(&context, request, &response);
        if (status.ok())
            BOOST_REQUIRE(response.message().UnpackTo(message));
        return status;
    }
    
    grpc::Status Delete(const Key & key)
    {
        DelReq request;
        *request.mutable_key() = key;
        DelResp response;
        grpc::ClientContext context;
        return stub->Delete(&context, request, &response);
    }
};

BOOST_FIXTURE_TEST_SUITE(service, Service)

BOOST_AUTO_TEST_CASE(put_get)
{
    schema::KeyInt message;
    message.set_int_key(5);
    
    Key key;
    BOOST_TEST(Put(message, &key).ok());
    BOOST_TEST(key.message_type() == "schema.KeyInt");
    BOOST_TEST(key.value() == "5");
    
    schema::KeyInt got;
    BOOST_TEST(Get(key, &got).ok());
    BOOST_TEST(got.DebugString() == message.DebugString());
}

// Unlike the marshaller tests, the server works on dynamic messages unpacked from Any
BOOST_AUTO_TEST_CASE(every_shape)
{
    std::vector< std::unique_ptr<Message> > messages;
    
    auto scalars = std::make_unique<schema::Scalars>();
    scalars->set_int_key(4);
    scalars->set_colour(schema::Scalars::BLUE);
    scalars->add_colours(schema::Scalars::GREEN);
    scalars->set_data(std::string("\0\xff", 2));
    scalars->set_real(0.1);
    scalars->add_strings("a");
    scalars->set_text("t");
    
    auto owner = std::make_unique<schema::Owner>();
    owner->set_int_key(1);
    *owner->mutable_scalars() = *scalars;
    owner->mutable_repeated_key()->add_int_key_repeated("x$y");
    owner->mutable_enum_key()->set_colour(schema::Scalars::GREEN);
    owner->mutable_message_key()->mutable_message_key()->set_int_(3);
    owner->mutable_external()->set_field_one_double(0.5);
    
    auto parent = std::make_unique<schema::RecursionParent>();
    parent->set_int_key(1);
    schema::RecursionChild * child = parent->add_children();
    child->set_int_key(2);
    child->mutable_parent()->set_int_key(1);
    
    auto inNonkeyable = std::make_unique<schema::KeyableInNonkeyableNested>();
    inNonkeyable->set_str_key("k");
    inNonkeyable->mutable_nested_nonkeyable()->mutable_nested_keyable()->set_int_key(7);
    inNonkeyable->mutable_nested_nonkeyable()->mutable_nested_keyable()->set_name("stored, not a stub");
    
    auto repeated = std::make_unique<schema::RepeatedNonKeyable>();
    repeated->set_int_key(3);
    repeated->add_items()->set_boolean(true);
    
    auto explicitKey = std::make_unique<schema::ExplicitKey>();
    explicitKey->set_int_key(8);
    explicitKey->mutable_other()->set_message_type("schema.KeyInt");
    
    auto maps = std::make_unique<schema::Maps>();
    maps->set_int_key(6);
    (*maps->mutable_scalars())["a"] = 1;
    (*maps->mutable_scalars())["b"] = 2;
    (*maps->mutable_keyable())["x"].set_int_key(5);
    (*maps->mutable_keyable())["x"].set_real(1.5);
    (*maps->mutable_keyable())["y"].set_int_key(7);
    (*maps->mutable_keyable())["y"].set_text("y");

    messages.push_back(std::move(scalars));
    messages.push_back(std::move(maps));
    messages.push_back(std::move(owner));
    messages.push_back(std::move(parent));
    messages.push_back(std::move(inNonkeyable));
    messages.push_back(std::move(repeated));
    messages.push_back(std::move(explicitKey));
    
    for (const auto & message: messages) {
        BOOST_TEST_CONTEXT(message->GetTypeName()) {
            Key key;
            BOOST_TEST_REQUIRE(Put(*message, &key).ok());
            
            std::unique_ptr<Message> got(message->New());
            BOOST_TEST_REQUIRE(Get(key, got.get()).ok());
            BOOST_TEST(got->DebugString() == message->DebugString());
        }
    }
}

BOOST_AUTO_TEST_CASE(get_missing)
{
    Key key;
    key.set_message_type("schema.KeyInt");
    key.set_field("int_key");
    key.set_value("1");
    
    schema::KeyInt got;
    BOOST_TEST(Get(key, &got).error_code() == grpc::StatusCode::NOT_FOUND);
}

BOOST_AUTO_TEST_CASE(get_unknown_type)
{
    Key key;
    key.set_message_type("schema.Missing");
    key.set_field("int_key");
    key.set_value("1");
    
    schema::KeyInt got;
    BOOST_TEST(Get(key, &got).error_code() == grpc::StatusCode::INVALID_ARGUMENT);
}

BOOST_AUTO_TEST_CASE(put_unknown_type)
{
    PutReq request;
    request.mutable_serializable()->set_type_url("type.googleapis.com/schema.Missing");
    PutResp response;
    grpc::ClientContext context;
    
    BOOST_TEST(stub->Put(&context, request, &response).error_code() == grpc::StatusCode::INVALID_ARGUMENT);
}

BOOST_AUTO_TEST_CASE(put_unparsable)
{
    PutReq request;
    request.mutable_serializable()->set_type_url("type.googleapis.com/schema.KeyInt");
    request.mutable_serializable()->set_value("\xff");
    PutResp response;
    grpc::ClientContext context;
    
    BOOST_TEST(stub->Put(&context, request, &response).error_code() == grpc::StatusCode::INVALID_ARGUMENT);
}

BOOST_AUTO_TEST_CASE(put_without_key)
{
    schema::NonKeyableNested::Nested message;
    message.set_boolean(true);
    
    BOOST_TEST(Put(message).error_code() == grpc::StatusCode::INVALID_ARGUMENT);
}

BOOST_AUTO_TEST_CASE(delete_message)
{
    schema::KeyInt message;
    message.set_int_key(6);
    Key key;
    BOOST_TEST_REQUIRE(Put(message, &key).ok());
    
    BOOST_TEST(Delete(key).ok());
    
    schema::KeyInt got;
    BOOST_TEST(Get(key, &got).error_code() == grpc::StatusCode::NOT_FOUND);
    
    key.set_message_type("schema.Missing");
    BOOST_TEST(Delete(key).error_code() == grpc::StatusCode::INVALID_ARGUMENT);
}

BOOST_AUTO_TEST_SUITE_END()
