#define BOOST_TEST_MODULE Marshaller
#include <boost/test/included/unit_test.hpp>

#include "fixture.h"

#include <atomic>
#include <thread>

#include <profanedb/test/protobuf/schema/nested.pb.h>


#define DEBUG_MESSAGE BOOST_TEST_MESSAGE(message.DebugString());           \
                      MessageTreeNode tree = marshaller->Marshal(message); \
                      BOOST_TEST_MESSAGE(tree.DebugString());

BOOST_FIXTURE_TEST_SUITE(marshal, Format)

BOOST_AUTO_TEST_CASE(int_key)
{
    schema::KeyInt message;
    message.set_int_key(17526); // TODO Should be random
    
    DEBUG_MESSAGE

    BOOST_TEST(std::to_string(message.int_key()) == tree.message().key().value());
}

BOOST_AUTO_TEST_CASE(string_key)
{
    schema::KeyStr message;
    message.set_string_key("hp9gh3bv3wgqq"); // TODO Should be random
    
    DEBUG_MESSAGE
    
    BOOST_TEST(message.string_key() == tree.message().key().value());
}

BOOST_AUTO_TEST_CASE(repeated_int_key)
{
    schema::RepeatedKeyInt message;
    message.add_int_key_repeated(29813);
    message.add_int_key_repeated(465560);
    message.add_int_key_repeated(8746);
    
    DEBUG_MESSAGE

    BOOST_TEST("$29813$465560$8746" == tree.message().key().value());
}

BOOST_AUTO_TEST_CASE(nonkeyable_nested)
{
    schema::NonKeyableNested message;
    message.set_int_key(98125489);
    message.mutable_nested_nonkeyable_message()->set_boolean(true);
    
    DEBUG_MESSAGE
}

BOOST_AUTO_TEST_CASE(keyable_nested)
{
    schema::KeyableNested message;
    message.set_str_key("oht24oh24t");
    message.mutable_nested_keyable()->set_int_key(11290142);
    
    DEBUG_MESSAGE

    // Only its key is set: a reference, not stored again
    BOOST_TEST(tree.children().empty());
}

BOOST_AUTO_TEST_CASE(keyable_nested_with_data)
{
    schema::Owner message;
    message.set_int_key(1);
    message.mutable_scalars()->set_int_key(11290142);
    message.mutable_scalars()->set_real(0.5);
    
    DEBUG_MESSAGE

    BOOST_REQUIRE(tree.children_size() == 1);
    BOOST_TEST("11290142" == tree.children(0).message().key().value());
}

BOOST_AUTO_TEST_CASE(message_as_key)
{
    schema::MessageAsKey message;
    message.mutable_message_key()->set_int_(12985433);
    message.mutable_message_key()->set_str("42ò3r2");
    message.mutable_message_key()->set_boolean(true);

    DEBUG_MESSAGE

    BOOST_TEST(message.message_key().SerializeAsString() == tree.message().key().value());
}

BOOST_AUTO_TEST_CASE(default_valued_key)
{
    schema::KeyInt zero;
    schema::KeyStr empty;
    
    Key zeroKey = marshaller->Marshal(zero).message().key();
    Key emptyKey = marshaller->Marshal(empty).message().key();
    
    BOOST_TEST(zeroKey.field() == "int_key");
    BOOST_TEST(zeroKey.value() == "0");
    BOOST_TEST(emptyKey.message_type() == "schema.KeyStr");
    BOOST_TEST(zeroKey.SerializeAsString() != emptyKey.SerializeAsString());
}

BOOST_AUTO_TEST_CASE(repeated_string_key_escaped)
{
    schema::RepeatedKeyStr joined;
    joined.add_int_key_repeated("x$y");
    schema::RepeatedKeyStr split;
    split.add_int_key_repeated("x");
    split.add_int_key_repeated("y");
    
    BOOST_TEST(marshaller->Marshal(joined).message().key().value() == "$x\\$y");
    BOOST_TEST(marshaller->Marshal(split).message().key().value() == "$x$y");
}

BOOST_AUTO_TEST_CASE(double_key)
{
    schema::ExternalNested a;
    a.set_field_one_double(1e-7);
    schema::ExternalNested b;
    b.set_field_one_double(2e-7);
    
    BOOST_TEST(marshaller->Marshal(a).message().key().value() == "1e-07");
    BOOST_TEST(marshaller->Marshal(b).message().key().value() == "2e-07");
}

BOOST_AUTO_TEST_CASE(enum_key)
{
    schema::EnumKey message;
    message.set_colour(schema::Scalars::BLUE);
    
    BOOST_TEST(marshaller->Marshal(message).message().key().value() == "4");
}

BOOST_AUTO_TEST_CASE(no_key_field)
{
    schema::NonKeyableNested::Nested message;
    message.set_boolean(true);
    
    BOOST_CHECK_THROW(marshaller->Marshal(message), std::invalid_argument);
}

BOOST_AUTO_TEST_SUITE_END()
#undef DEBUG_MESSAGE

static void Load(const fs::path & schema)
{
    Loader loader(
        std::make_unique<Loader::RootSourceTree>(std::vector<fs::path>{
            PROTOBUF_PROTO_DIR, PROFANEDB_SRC_DIR}),
        std::make_unique<Loader::RootSourceTree>(std::vector<fs::path>{schema}));
}

// Build a Loader for one of the schema directories in invalid/
static void LoadInvalid(const std::string & directory)
{
    Load(PROFANEDB_SRC_DIR "/../test/profanedb/test/protobuf/invalid/" + directory);
}

BOOST_AUTO_TEST_SUITE(loader)

BOOST_AUTO_TEST_CASE(missing_directory)
{
    BOOST_CHECK_THROW(LoadInvalid("does_not_exist"), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(syntax_error)
{
    BOOST_CHECK_THROW(LoadInvalid("syntax_error"), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(two_keys)
{
    BOOST_CHECK_THROW(LoadInvalid("two_keys"), std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(map_key)
{
    BOOST_CHECK_THROW(LoadInvalid("map_key"), std::invalid_argument);
}

// Made here, as git can't be trusted with a symlink loop
BOOST_AUTO_TEST_CASE(symlinks)
{
    const fs::path schema = fs::temp_directory_path() / fs::unique_path("profanedb-schema-%%%%-%%%%");
    fs::create_directories(schema / "sub");
    fs::copy_file(PROFANEDB_SRC_DIR "/../test/profanedb/test/protobuf/schema/nested.proto",
                  schema / "sub" / "nested.proto");
    fs::create_directory_symlink(".", schema / "loop");
    fs::create_directory_symlink("sub", schema / "alias");

    // Each reaches nested.proto again, under another name
    BOOST_CHECK_NO_THROW(Load(schema));

    fs::remove_all(schema);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_FIXTURE_TEST_SUITE(roundtrip, Format)

BOOST_AUTO_TEST_CASE(missing_key)
{
    Key key;
    key.set_message_type("schema.KeyInt");
    key.set_field("int_key");
    key.set_value("424242");
    BOOST_TEST(!db->Get(key));
}

BOOST_AUTO_TEST_CASE(put_returns_key)
{
    schema::KeyInt message;
    message.set_int_key(9);
    Key key = db->Put(message);
    BOOST_TEST(key.message_type() == "schema.KeyInt");
    BOOST_TEST(key.value() == "9");
}

BOOST_AUTO_TEST_CASE(nonkeyable_nested)
{
    schema::NonKeyableNested message;
    message.set_int_key(3);
    message.mutable_nested_nonkeyable_message()->set_boolean(true);
    RoundTrip(message);
}

BOOST_AUTO_TEST_CASE(keyable_nested)
{
    schema::KeyableNested message;
    message.set_str_key("parent");
    message.mutable_nested_keyable()->set_int_key(5);
    RoundTrip(message);
}

BOOST_AUTO_TEST_CASE(repeated_keyable)
{
    schema::RecursionParent message;
    message.set_int_key(1);
    message.add_children()->set_int_key(2);
    message.add_children()->set_int_key(3);
    RoundTrip(message);
}

BOOST_AUTO_TEST_CASE(keyable_in_nonkeyable)
{
    schema::KeyableInNonkeyableNested message;
    message.set_str_key("k");
    message.mutable_nested_nonkeyable()->mutable_nested_keyable()->set_int_key(7);
    message.mutable_nested_nonkeyable()->mutable_nested_keyable()->set_name("stored, not a stub");
    RoundTrip(message);
}

BOOST_AUTO_TEST_CASE(repeated_nonkeyable)
{
    schema::RepeatedNonKeyable message;
    message.set_int_key(3);
    message.add_items()->set_boolean(true);
    message.add_items()->set_boolean(false);
    RoundTrip(message);
}

BOOST_AUTO_TEST_CASE(default_key)
{
    schema::KeyInt message;
    RoundTrip(message);
}

BOOST_AUTO_TEST_CASE(explicit_key_field)
{
    schema::ExplicitKey message;
    message.set_int_key(8);
    message.mutable_other()->set_message_type("schema.KeyInt");
    message.mutable_other()->set_value("1");
    RoundTrip(message);
}

BOOST_AUTO_TEST_CASE(key_only_stubs)
{
    // Nested messages with only their key are references: not stored,
    // and read back from the key alone
    schema::Owner message;
    message.set_int_key(1);
    message.mutable_scalars()->set_int_key(0);
    message.mutable_repeated_key()->add_int_key_repeated("x$y");
    message.mutable_repeated_key()->add_int_key_repeated("z\\");
    message.mutable_enum_key()->set_colour(schema::Scalars::BLUE);
    message.mutable_message_key()->mutable_message_key()->set_str("s");
    message.mutable_external()->set_field_one_double(0.25);
    RoundTrip(message);
}

BOOST_AUTO_TEST_CASE(nested_with_data_is_stored)
{
    schema::Owner owner;
    owner.set_int_key(1);
    owner.mutable_scalars()->set_int_key(4);
    owner.mutable_scalars()->set_real(0.5);
    db->Put(owner);
    
    std::unique_ptr<Message> scalars = db->Get(marshaller->Marshal(owner.scalars()).message().key());
    BOOST_REQUIRE(scalars);
    BOOST_TEST(scalars->DebugString() == owner.scalars().DebugString());
}

BOOST_AUTO_TEST_CASE(key_only_does_not_overwrite)
{
    schema::Scalars scalars;
    scalars.set_int_key(4);
    scalars.set_real(0.5);
    Key scalarsKey = db->Put(scalars);
    
    schema::Owner owner;
    owner.set_int_key(1);
    owner.mutable_scalars()->set_int_key(4);
    Key ownerKey = db->Put(owner);
    
    BOOST_TEST(db->Get(scalarsKey)->DebugString() == scalars.DebugString());
    
    // The reference resolves to the stored message
    *owner.mutable_scalars() = scalars;
    BOOST_TEST(db->Get(ownerKey)->DebugString() == owner.DebugString());
}

BOOST_AUTO_TEST_CASE(cycle)
{
    schema::RecursionParent parent;
    parent.set_int_key(1);
    schema::RecursionChild * child = parent.add_children();
    child->set_int_key(2);
    child->mutable_parent()->set_int_key(1);
    RoundTrip(parent);
    
    // From the child: the parent is resolved, the child within it is a stub
    schema::RecursionChild expected;
    expected.set_int_key(2);
    expected.mutable_parent()->set_int_key(1);
    expected.mutable_parent()->add_children()->set_int_key(2);
    
    std::unique_ptr<Message> got = db->Get(marshaller->Marshal(*child).message().key());
    BOOST_REQUIRE(got);
    BOOST_TEST(got->DebugString() == expected.DebugString());
}

BOOST_AUTO_TEST_CASE(delete_message)
{
    schema::KeyInt message;
    message.set_int_key(9);
    Key key = db->Put(message);
    
    db->Delete(key);
    BOOST_TEST(!db->Get(key));
    
    // Deleting again is not an error
    db->Delete(key);
}

BOOST_AUTO_TEST_CASE(deleted_reference_reads_as_stub)
{
    schema::Owner owner;
    owner.set_int_key(1);
    owner.mutable_scalars()->set_int_key(4);
    owner.mutable_scalars()->set_real(0.5);
    Key ownerKey = db->Put(owner);
    
    db->Delete(marshaller->Marshal(owner.scalars()).message().key());
    
    owner.mutable_scalars()->clear_real();
    BOOST_TEST(db->Get(ownerKey)->DebugString() == owner.DebugString());
}

BOOST_AUTO_TEST_CASE(scalars)
{
    schema::Scalars message;
    message.set_int_key(4);
    message.set_colour(schema::Scalars::BLUE);
    message.add_colours(schema::Scalars::GREEN);
    message.add_colours(schema::Scalars::RED);
    message.set_data(std::string("\0\xff", 2));
    message.set_real(0.1);
    message.add_strings("a");
    message.add_strings("b");
    message.set_number(42);
    RoundTrip(message);
}

BOOST_AUTO_TEST_CASE(maps)
{
    schema::Maps message;
    message.set_int_key(1);
    (*message.mutable_scalars())["a"] = 1;
    (*message.mutable_scalars())["b"] = 2;

    // One stored with its data, one a reference to a message stored before
    schema::Scalars referenced;
    referenced.set_int_key(3);
    referenced.set_real(0.5);
    db->Put(referenced);

    (*message.mutable_keyable())["stored"].set_int_key(2);
    (*message.mutable_keyable())["stored"].add_strings("s");
    (*message.mutable_keyable())["reference"].set_int_key(3);
    Key key = db->Put(message);

    (*message.mutable_keyable())["reference"] = referenced;
    std::unique_ptr<Message> got = db->Get(key);
    BOOST_REQUIRE(got);
    BOOST_TEST(got->DebugString() == message.DebugString());
}

// The gRPC server calls Db from several threads at once
BOOST_AUTO_TEST_CASE(concurrent)
{
    // Boost.Test assertions are not thread-safe, so threads only count failures
    std::atomic<int> failures = 0;
    std::vector<std::thread> threads;

    for (int t = 0; t < 8; t++)
        threads.emplace_back([&, t]() {
            for (int i = 0; i < 25; i++) {
                const int key = t * 1000 + i;

                schema::Owner owner;
                owner.set_int_key(key);
                owner.mutable_scalars()->set_int_key(key);
                owner.mutable_scalars()->set_real(t + i / 100.0);
                owner.mutable_external()->set_field_one_double(key);

                schema::RecursionParent parent;
                parent.set_int_key(key);
                schema::RecursionChild * child = parent.add_children();
                child->set_int_key(key);
                child->mutable_parent()->set_int_key(key);

                try {
                    for (const Message * message: {(const Message *) &owner, (const Message *) &parent}) {
                        Key stored = db->Put(*message);
                        std::unique_ptr<Message> got = db->Get(stored);
                        if (!got || got->DebugString() != message->DebugString())
                            failures++;

                        db->Delete(stored);
                        if (db->Get(stored))
                            failures++;
                    }
                } catch (const std::exception &) {
                    failures++;
                }
            }
        });

    for (auto & thread: threads)
        thread.join();

    BOOST_TEST(failures == 0);
}

BOOST_AUTO_TEST_SUITE_END()
