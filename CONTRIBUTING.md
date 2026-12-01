# Contributions are welcome!

ProfaneDB is at a very early stage, so any contribution is of great help!  
Pull requests, bugs reports, enhancements and suggestions are very appreciated.

Being just a prototype tool I'm developing for some of my projects
I might overlook some features or deem them unimportant,
however do feel free to bring forward your use case,
and different choices might turn out to be better for ProfaneDB!


## Boy Scout Rule

Being a Scout myself I feel obliged to enforce the Boy Scout Rule,
and ask contributors to

> Leave this world a bit better than you found it.

Especially at this time of quick development and testing,
I'm already starting to work on this as I myself left the codebase very messy...


## Tests

Tests use Boost.Test and run with `ctest` (see the README for the build).
GitHub Actions builds and tests every push to `master` and every pull request,
on Linux and macOS, once more under AddressSanitizer,
and once with the oldest protobuf supported (the library only, as gRPC needs the newest).

On macOS, a sanitizer build with Nix's clang hangs at startup.
Run the Linux job in a container instead (Docker, OrbStack, …), the `profanedb-nix` volume keeps `/nix` between runs:

```sh
docker run --rm -v profanedb-nix:/nix -v "$PWD":/src:ro -w /src \
  -e CXXFLAGS='-fsanitize=address -fno-omit-frame-pointer' -e LDFLAGS=-fsanitize=address \
  nixos/nix nix-shell -I nixpkgs=https://github.com/NixOS/nixpkgs/archive/9aa1957a97793db1ac0df0b9f6a9d1da286a24f9.tar.gz --run '
    cmake -S . -B /tmp/build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_PROFANEDB_SERVER=ON -DBUILD_TESTS=ON &&
    cmake --build /tmp/build &&
    ctest --test-dir /tmp/build --output-on-failure'
```

ThreadSanitizer is not used: under it protobuf's headers change every message's layout,
so it only works with protobuf, abseil and gRPC built with it too.