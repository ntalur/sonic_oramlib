# SONIC Artifact

## requirements

- ubuntu 22.04 x86_64 tested
- sgx driver, ensure `/dev/sgx_enclave` and `/dev/sgx_provision`
- docker

## native (non-sgx)

**NOTE: native runs directly on the host OS.** this is intended for development, or for tdx/sev cvms, where the host OS is trusted.

container:
```sh
docker build -t localhost/sonic2-native -f docker/sonic2_native.docker .
docker run --rm -it -v "$PWD":/prj localhost/sonic2-native
```

build:
```sh
CC=clang CXX=clang++ cmake -G Ninja -B build-clang-release -DCMAKE_BUILD_TYPE=Release -DSONIC_BUILD_APPLICATIONS=ON
cmake --build build-clang-release --parallel
```

## sgx

container:
```sh
docker build -t localhost/sonic2-sgx -f docker/sonic2_sgx.docker .
docker run --privileged --device /dev/sgx_enclave:/dev/sgx_enclave --device /dev/sgx_provision:/dev/sgx_provision --rm -it -v "$PWD":/prj localhost/sonic2-sgx bash
```

build:
```sh
CC=clang CXX=clang++ cmake -G Ninja -B build-sgx-clang -DCMAKE_BUILD_TYPE=Release -DSONIC_PLATFORM=sgx -DSONIC_DEMO_SGX_MODE=HW -DSONIC_BUILD_APPLICATIONS=ON -DSONIC_BUILD_DISTRIBUTED=ON
cmake --build build-sgx-clang --parallel
```

check:
```sh
./build-sgx-clang/bin/sonic_demo_sgx -h
```

## graphmap

sgx:
```sh
./build-sgx-clang/bin/sonic_demo_sgx pathoram experiment -N 65536 -B 64 -Z 4 -m 1024
```

native:
```sh
./build-clang-release/bin/sonic_oram_demo pathoram experiment -N 65536 -B 64 -Z 4 -m 1024
```

expected: `pathoram experiment ok`.

## sonic

sgx:
```sh
./build-sgx-clang/bin/sonic_demo_sgx zingoram experiment -N 65536 -B 64 -Z 8 -S 12 --routing-depth 3 --evict-batch 1 -T 1 -m 1024
./build-sgx-clang/bin/sonic_demo_sgx zingoram-disjoint experiment -N 65536 -B 64 -Z 8 -S 12 --routing-depth 3 --evict-batch 1 -T 1 --disjoint-epoch 1024 -m 1024
```

native:
```sh
./build-clang-release/bin/sonic_oram_demo zingoram experiment -N 65536 -B 64 -Z 8 -S 12 --routing-depth 3 --evict-batch 1 -T 1 -m 1024
./build-clang-release/bin/sonic_oram_demo zingoram-disjoint experiment -N 65536 -B 64 -Z 8 -S 12 --routing-depth 3 --evict-batch 1 -T 1 --disjoint-epoch 1024 -m 1024
```

expected: `zingoram experiment ok` and `zingoram-disjoint experiment ok`.

## map

algorithm sources:

- `src/sonic_omap`: OMAP and subORAM code
    - O2TH OMAP: `src/sonic_omap/src/sonic/omap/o2th`
    - PMChain OMAP: `src/sonic_omap/src/sonic/omap/pmchain`
- `src/sonic_oram`: GraphMap and SONIC ORAM code
    - GraphMap ORAM: `src/sonic_oram/src/sonic/oram/pathoram`
    - SONIC ORAM: `src/sonic_oram/src/sonic/oram/zingoram`

application entrypoints:

- `src/apps`: demo applications
    - SONIC Demo CLI: `src/apps/sonic_demo`
    - Distributed OMAP CLI: `src/apps/scooby_node`

supporting libraries:

- `src/sonic_crypto`: crypto library
- `src/sonic_dist`: distributed library
- `src/sonic_obliv`: oblivious primitives library
- `src/sonic_sgxbridge`: sgx support library
- `src/sonic_sortshuffle`: oblivious sort/shuffle library
- `src/sonic_threads`: threading library
- `src/sonic_util`: utility library
- `src/compat`: platform glue
