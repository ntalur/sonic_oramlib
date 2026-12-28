# SONIC++

In [SONIC][paper] (USENIX Security 2026), we introduced the first concurrent, doubly oblivious tree ORAM for trusted execution environments (TEEs).

**SONIC++** is our optimized implementation of SONIC. We use SONIC’s forest layout for both parallel access and parallel eviction.

**[Parallel access][access].** We group requests by the subtree containing each block’s current leaf. We process subtrees in parallel, with one reader per subtree. The reader [scans the path and stash][scan] for each request. This eliminates the extra dummy slots and bucket reshuffles SONIC uses to support concurrent readers in the same bucket.

**[Greedy eviction][eviction].** We implement SONIC’s greedy multipath eviction with optimized oblivious primitives and SIMD. For small blocks, we use [oblivious expansion][placement]. For large blocks, we use a [Waksman network][waksman].

## Use SONIC++

The ORAM [tree client][access] supports individual accesses and parallel batches of distinct addresses. The caller supplies the current and next leaf positions for each access.

### Position map

The position map can be stored by any oblivious array, or implicitly in a data structure. The choice of position map depends on the target workload.

For the high-throughput setting in our paper, our PMCHAIN construction uses a parallel oblivious hashtable to store the position map, and a SONIC tree to store data.
PMCHAIN trades latency for throughput by amortizing a scan of the position map across a large batch of requests.

For the low-latency setting, the position map can be accessed obliviously using established techniques such as [recursive ORAM][recursive] or [ODS pointers][ods].

### Build

Build the C++20 project on x86-64 with Clang, CMake, Ninja and OpenSSL.
For supported hardware, enable AVX-512 with `-DSONIC_ENABLE_AVX512=ON`.

```sh
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

## Reproduce SONIC

Our original [SONIC artifact][artifact] earned all three USENIX Security 2026
badges, including **Results Reproduced**. The [artifact appendix][appendix]
gives the steps to reproduce the paper’s experiments.

[paper]: https://www.usenix.org/conference/usenixsecurity26/presentation/talur
[waksman]: https://doi.org/10.1145/321439.321449
[recursive]: https://doi.org/10.1007/978-3-642-25385-0_11
[ods]: https://doi.org/10.1145/2660267.2660314
[artifact]: https://zenodo.org/records/21522021
[appendix]: https://www.usenix.org/system/files/usenixsecurity26-artifact-talur.pdf#page=2
[access]: src/sonic_oram/src/sonic/oram/sonicpp/client.hpp
[scan]: src/sonic_oram/src/sonic/oram/sonicpp/subtree.hpp
[eviction]: src/sonic_oram/src/sonic/oram/sonicpp/eviction.hpp
[placement]: src/sonic_oram/src/sonic/oram/sonicpp/placement.hpp
