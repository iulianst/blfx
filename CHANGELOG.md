# Changelog

## [0.4.0](https://github.com/iulianst/blfx/compare/v0.3.0...v0.4.0) (2027-01-02)


### ⚠ BREAKING CHANGES

* build with the vendored zlib-ng by default (check out vendors/zlib-ng, or set BLFX_USE_VENDORED_ZLIB_NG=OFF for zlib)

### Features

* add Python bindings for the reader ([2bc0623](https://github.com/iulianst/blfx/commit/2bc0623d361e52e333808d11ef05a377a07d1130))
* build with the vendored zlib-ng by default (check out vendors/zlib-ng, or set BLFX_USE_VENDORED_ZLIB_NG=OFF for zlib) ([62c8b3a](https://github.com/iulianst/blfx/commit/62c8b3a0ccb6c934c705f14e6b5a5dc958ee5627))
* detect concurrent calls on one reader or writer in debug-views builds ([44798b3](https://github.com/iulianst/blfx/commit/44798b38ef074ccd8732a481e208f4a59fb4f528))
* read BLF objects in batches and as columns in Python ([6043dd4](https://github.com/iulianst/blfx/commit/6043dd4d47c8b5515df6c688bcaaac317fdc7780))
* write BLF files from Python ([29eff68](https://github.com/iulianst/blfx/commit/29eff68ef1f666c32c606247a8394958dad3b7be))


### Bug Fixes

* export the functions of a shared library built with clang ([aecc111](https://github.com/iulianst/blfx/commit/aecc11160a5f3af0022bd31dc0356fa63915cb60))
* limit what BLFreeObject frees when a read record could not be kept ([0bdc49c](https://github.com/iulianst/blfx/commit/0bdc49c740d1a996ff64b258e3eb064ff5995b17))


### Performance

* build small C++ messages in one pass ([1822ed0](https://github.com/iulianst/blfx/commit/1822ed0f6fe43f6c7763c8c7878dd578d3495214))
* cheaper C interface reads and a short wait for a second thread ([97fea74](https://github.com/iulianst/blfx/commit/97fea741e7fbeea1ca0b5804e6ea73e400f7e248))
* copy the C write path's fixed rows in runs ([aab5d25](https://github.com/iulianst/blfx/commit/aab5d25fdad95fb86deab62193e228c9c8961976))
* find C handles without a shared lock and frame each C read once ([0bdc49c](https://github.com/iulianst/blfx/commit/0bdc49c740d1a996ff64b258e3eb064ff5995b17))
* keep a freed block for the next read in the C interface ([d19205b](https://github.com/iulianst/blfx/commit/d19205b343acc7ee6973c1a1a37014cd5b6b769a))
* open large files without walking every container ([03ac632](https://github.com/iulianst/blfx/commit/03ac63288df97f5960c1afa4a7856e9c8e1dbb3a))
* read and write small messages with less fixed cost per object ([8c85161](https://github.com/iulianst/blfx/commit/8c85161a95a70540ac024b25288553a8f40e4e9b))
* read BLF files faster in MSVC builds ([8c4185c](https://github.com/iulianst/blfx/commit/8c4185c542a23c9c1e9318e763ef17c858b46bb0))
* write large uncompressed files faster on Windows ([a8c76ae](https://github.com/iulianst/blfx/commit/a8c76aeb783fbb032664cd793e2943625e9ee3d5))
* write small messages with less work per message ([d2229d1](https://github.com/iulianst/blfx/commit/d2229d1784beed02327073d5cd378720b1e5d10f))
* write small objects with less fixed cost each ([fca9a04](https://github.com/iulianst/blfx/commit/fca9a049937a424556fb98486678dbeb09b31ef6))

## [0.3.0](https://github.com/iulianst/blfx/compare/v0.2.0...v0.3.0) (2026-12-10)


### ⚠ BREAKING CHANGES

* refuse objects whose time offset reaches 2^63 nanoseconds
* renumber the reserved object type constants as binlog 5.9.2 does

### Features

* add a C function that turns the sync at close off ([2f007e5](https://github.com/iulianst/blfx/commit/2f007e50a9856f824734a9631da9304f6680df2e))
* add binlog 5.9.2's object type and application ID constants ([d8269d6](https://github.com/iulianst/blfx/commit/d8269d6230a21385964273366973fd5be16c7365))
* add BLCreateFileEx3W ([d8269d6](https://github.com/iulianst/blfx/commit/d8269d6230a21385964273366973fd5be16c7365))
* enumerate metadata documents from the closing tail ([71eccec](https://github.com/iulianst/blfx/commit/71eccec5c93bcfe59af02f95b13e4b8195e5ffea))
* let a writer skip the sync to disk at close ([2f007e5](https://github.com/iulianst/blfx/commit/2f007e50a9856f824734a9631da9304f6680df2e))
* list comment attributes sorted by name, one per name, as the reference library does ([71eccec](https://github.com/iulianst/blfx/commit/71eccec5c93bcfe59af02f95b13e4b8195e5ffea))
* read and write CAN XL channel frames and error frames ([876cabb](https://github.com/iulianst/blfx/commit/876cabb25028bc79309d0a668a0fc8aaed320bbd))
* read and write video sync, MACsec, 10BASE-T1S and tunnel decoder objects ([876cabb](https://github.com/iulianst/blfx/commit/876cabb25028bc79309d0a668a0fc8aaed320bbd))
* read closing tails and final regions of several containers ([71eccec](https://github.com/iulianst/blfx/commit/71eccec5c93bcfe59af02f95b13e4b8195e5ffea))
* refuse a predefined BL_WCHAR of the wrong width and take a 2-byte one on Windows ([d8269d6](https://github.com/iulianst/blfx/commit/d8269d6230a21385964273366973fd5be16c7365))
* renumber the reserved object type constants as binlog 5.9.2 does ([2c9335b](https://github.com/iulianst/blfx/commit/2c9335bb704333a70de682ab73e873e10b11f81f))
* report the start time's nanoseconds and time zone in the file statistics ([d8269d6](https://github.com/iulianst/blfx/commit/d8269d6230a21385964273366973fd5be16c7365))
* set the measurement start with its nanoseconds and time zone ([82b0879](https://github.com/iulianst/blfx/commit/82b08794d3c2089c1f15c003bc2f667d30cb73d4))
* write comment attributes ([71eccec](https://github.com/iulianst/blfx/commit/71eccec5c93bcfe59af02f95b13e4b8195e5ffea))
* write metadata documents ([71eccec](https://github.com/iulianst/blfx/commit/71eccec5c93bcfe59af02f95b13e4b8195e5ffea))
* write the closing tail with its seek index ([71eccec](https://github.com/iulianst/blfx/commit/71eccec5c93bcfe59af02f95b13e4b8195e5ffea))


### Bug Fixes

* avoid a use after free when write(object_view) is given the sink's own memory ([ee8b0a7](https://github.com/iulianst/blfx/commit/ee8b0a7e690670029f006bc00332f38ac582d034))
* compress each container at the level in force when it is written ([71eccec](https://github.com/iulianst/blfx/commit/71eccec5c93bcfe59af02f95b13e4b8195e5ffea))
* expect a null empty data pointer for CAN XL objects in the C interface fuzz target ([876cabb](https://github.com/iulianst/blfx/commit/876cabb25028bc79309d0a668a0fc8aaed320bbd))
* give the bare start time for a last object without a time unit ([2a07953](https://github.com/iulianst/blfx/commit/2a0795359f09f3bca665ea4b22ea82297110d95c))
* refuse objects whose time offset reaches 2^63 nanoseconds ([24586c0](https://github.com/iulianst/blfx/commit/24586c0d29a6f7810346fb84e67a592c674521e5))
* set the size to 0 for an unknown comment attribute name, as the reference library does ([82b0879](https://github.com/iulianst/blfx/commit/82b08794d3c2089c1f15c003bc2f667d30cb73d4))
* zero every closing-region byte a failed write may have landed, and name unlisted metadata documents at close ([71eccec](https://github.com/iulianst/blfx/commit/71eccec5c93bcfe59af02f95b13e4b8195e5ffea))

## [0.2.0](https://github.com/iulianst/blfx/compare/v0.1.1...v0.2.0) (2026-12-07)


### ⚠ BREAKING CHANGES

* encode typed objects in place and refuse writer calls made from inside encode_to

### Features

* add an optional zlib-ng build and release archives ([#15](https://github.com/iulianst/blfx/issues/15)) ([0b23c70](https://github.com/iulianst/blfx/commit/0b23c7046f89fb7d61b3e13525a3c4cf54f76b9b))
* encode typed objects with one size-and-encode call ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))


### Bug Fixes

* refuse writer calls made from inside a sink callback ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))


### Performance

* check the object signature from the copied header bytes ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* decode an object's header once into the view ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* encode typed objects in place and refuse writer calls made from inside encode_to ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* fill C read blocks without a zero pass and reuse freed map nodes ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* give C reads the object's bytes without decoding its header ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* look up object types by number in a constant-time table ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* pass written objects to the writer's checks without building a view ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* plan a typed encode once ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* read a whole fixed part after one size check ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* reuse the view's decoded header in typed decodes ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* serve a peeked header in place when one payload holds it ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* test for a pending crossing before settling in C reads ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* write stored containers from the payload buffer ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))
* zero only the fixed part of a C write's disk form ([399599b](https://github.com/iulianst/blfx/commit/399599bb286b5c47bbfc69664f65e3c71d3f17f5))

## [0.1.1](https://github.com/iulianst/blfx/compare/v0.1.0...v0.1.1) (2026-12-06)


### Performance

* copy object headers in one piece and index the C read layouts ([8487bb1](https://github.com/iulianst/blfx/commit/8487bb16cb17fceb66b143b2c808b7de783c194e))
* seek with the whole multi-object index and the library's entry rule ([60d2a88](https://github.com/iulianst/blfx/commit/60d2a88a4a707f1e54819c069936cc4369b60f68))

## [0.1.0](https://github.com/iulianst/blfx/compare/v0.1.0...v0.1.0) (2026-12-06)


### Features

* add BLCreateFileEx2 and the callback interfaces ([327c499](https://github.com/iulianst/blfx/commit/327c4991bfeb35b933379fd07bdb60d15608f6d9))
* add byte helpers, checked arithmetic, I/O sources and sinks, and result ([4a0b89c](https://github.com/iulianst/blfx/commit/4a0b89c2a20287fa2c63ef8c6c231c716d70f8bc))
* add C handles, file creation, setters, flushing and statistics ([4fa2275](https://github.com/iulianst/blfx/commit/4fa2275640db2bda32081e7ffeec603a97848914))
* add the binlog-compatible C header with constants, types and macros ([2b0e095](https://github.com/iulianst/blfx/commit/2b0e0953a7f278d836d0ea0e1967d016bb7b5b67))
* add the type table, header decoding, timestamps and the typed-decode framework ([c0a119a](https://github.com/iulianst/blfx/commit/c0a119ae9bfcb637091bf0d3abd6b68a10c01006))
* add the writer with containers, padding and header rewrite at close ([8bb006e](https://github.com/iulianst/blfx/commit/8bb006ed325f36168e0ae467c60d250c324735bc))
* declare the CAN and general C structs with layout tests ([b9596f4](https://github.com/iulianst/blfx/commit/b9596f400abda7fff38a8b153b172a564396de48))
* declare the Ethernet and FlexRay C structs with layout tests ([0797f58](https://github.com/iulianst/blfx/commit/0797f5877872de379920634acda1e3a801d2902a))
* declare the LIN C structs with layout tests ([eee4bab](https://github.com/iulianst/blfx/commit/eee4babf0ed4e572468d10ad5f495fee8faa57d7))
* declare the MOST and TPDiag C structs with layout tests ([c8348b2](https://github.com/iulianst/blfx/commit/c8348b2399007da11c6b9caebaba172c92f57598))
* decode and encode CAN FD 64 messages and error frames ([2fcfb0c](https://github.com/iulianst/blfx/commit/2fcfb0c6f42a532aa7ee0723017784c9f4b2f817))
* decode and encode the Ethernet objects ([ff52fbd](https://github.com/iulianst/blfx/commit/ff52fbd923b2f002c224d30336908091cce53e16))
* decode and encode the fixed-size CAN objects ([cd9f556](https://github.com/iulianst/blfx/commit/cd9f556ff8e9f816d9282a50a0f7f7f001faea54))
* decode and encode the fixed-size general, AFDX and A429 objects ([36560c7](https://github.com/iulianst/blfx/commit/36560c7d816218c50b40491db070d5e686972c19))
* decode and encode the fixed-size MOST objects ([dd121e9](https://github.com/iulianst/blfx/commit/dd121e9ce947494f774a7931be71971e95352221))
* decode and encode the FlexRay objects ([b666be0](https://github.com/iulianst/blfx/commit/b666be096c2b498d748c94a4c737c87d86535ccc))
* decode and encode the LIN objects without versioned layouts ([4d1daed](https://github.com/iulianst/blfx/commit/4d1daed10687176bda1cb8dc05701d3810f909bc))
* decode and encode the test structure object and wide strings ([a2ac9b0](https://github.com/iulianst/blfx/commit/a2ac9b04aa45293e0c2e7109b6572b28f6ca1047))
* decode and encode the variable-length general objects ([29d4eae](https://github.com/iulianst/blfx/commit/29d4eae78ff87715dbef63bd173d1cbbf264ef36))
* decode and encode the variable-length MOST and TPDiag objects ([be59a5f](https://github.com/iulianst/blfx/commit/be59a5fbd70746e0fe447a35d4529f4a1d952e9d))
* decode and encode the versioned LIN objects ([f15b8d9](https://github.com/iulianst/blfx/commit/f15b8d91a915b7820ae5a5b8e916a79f66ce5094))
* decode the seek index and seek by time ([a229ba8](https://github.com/iulianst/blfx/commit/a229ba82af0222d07d4d837d6c2ac8ec01018a79))
* frame objects across containers and add the reader ([494034a](https://github.com/iulianst/blfx/commit/494034a2da648388c37738484af56bfe65e7f242))
* free objects, seek by time and read comment attributes through the C interface ([89bf98a](https://github.com/iulianst/blfx/commit/89bf98a813c520ad5d02432c47a4379f6148def6))
* parse and write the file statistics header and the last-object time ([c847fe4](https://github.com/iulianst/blfx/commit/c847fe4c51ca8f03c99e8eee5e55e0482a218e8a))
* peek, skip and read fixed-layout objects through the C interface ([c39daf5](https://github.com/iulianst/blfx/commit/c39daf5392d72bc5204a4dbbddadf1b53c3329e0))
* read log containers with payload caps, pad tolerance and recovery ([6aff50e](https://github.com/iulianst/blfx/commit/6aff50e02a2193f9092c7da42b03135c1f282e2f))
* read variable-length objects through the C interface with bounded parts ([d239f63](https://github.com/iulianst/blfx/commit/d239f63e35d64d50011b8e554facc79847907e89))
* support 32-bit Windows as an experimental target ([989e5a5](https://github.com/iulianst/blfx/commit/989e5a5838efc64b5f9e1bae49b320e689c41056))
* validate the closing tail and read tail objects and comment attributes ([f9556e9](https://github.com/iulianst/blfx/commit/f9556e94a21b33e1000706901e8befe8b0d7f7d1))
* write objects through the C interface with memory-to-disk conversion ([9e7dfe6](https://github.com/iulianst/blfx/commit/9e7dfe6a206c8b1627fe358f24ca50a248e5d0bf))


### Bug Fixes

* bound C frees by the read size and harden the writer and reader ([5328f47](https://github.com/iulianst/blfx/commit/5328f47b035f1782b939da236da92326ffb4fb37))
* flag a CAN data length code above its stated maximum ([3e1bf32](https://github.com/iulianst/blfx/commit/3e1bf328f5be9daf08f463a22abd9672bce7f426))


### Build System

* add the CMake skeleton, licence text and format-notes outline ([985e0d7](https://github.com/iulianst/blfx/commit/985e0d7a1b38f416a26164d28eda6b9fe48a618a))
* install the licence texts ([7b51066](https://github.com/iulianst/blfx/commit/7b51066811133d65f69b0c872c5ca78590b29e96))


### CI

* release with release-please, draft releases and C++ archives ([b632d55](https://github.com/iulianst/blfx/commit/b632d550cd16d8ad7b95639567e3121ae1802043))
