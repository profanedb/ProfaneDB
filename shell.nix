# Build environment, pinned so CI and local builds get the same dependencies
# (protobuf 34.1, gRPC 1.80, RocksDB 10.10, Boost 1.89):
#   nix-shell --run 'cmake -S . -B build -G Ninja -DBUILD_TESTS=ON && cmake --build build'
# `--argstr protobuf protobuf_25` picks another protobuf, the oldest supported for one.
# gRPC is built with the default protobuf, so then it is left out: build without the server.
{ pkgs ? import (fetchTarball {
    url = "https://github.com/NixOS/nixpkgs/archive/9aa1957a97793db1ac0df0b9f6a9d1da286a24f9.tar.gz";
    sha256 = "0ylixxka8if69x4q3iyx35dmvxlvi8hfwmkv4mk8mcl43z3vjmlz";
  }) { }
, protobuf ? "protobuf"
}:

pkgs.mkShell {
  packages = with pkgs; [
    cmake ninja pkg-config
    pkgs.${protobuf} rocksdb boost
  ] ++ lib.optionals (protobuf == "protobuf") [
    grpc abseil-cpp openssl zlib c-ares re2
  ];
}
