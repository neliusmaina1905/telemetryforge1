cmake_minimum_required(VERSION 3.20)

project(telemetry-forge C)

# ---------------------------------------------------------------------------
# Language: strict C99, no compiler extensions.
# ---------------------------------------------------------------------------
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Compiler gate: MemorySanitizer is Clang-only, and the whole corpus is built
# and validated with clang-18. Refuse to configure with anything else so we
# never silently produce an un-sanitizable tree.
# ---------------------------------------------------------------------------
if(NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
    message(FATAL_ERROR
        "telemetry-forge must be built with Clang (expected clang-18); "
        "detected C compiler is '${CMAKE_C_COMPILER_ID}'. "
        "MemorySanitizer is Clang-only, so other compilers are unsupported.")
endif()

# ---------------------------------------------------------------------------
# Core module sources. One static library per build config is produced from
# exactly these files so tests can link whichever config they need.
# ---------------------------------------------------------------------------
set(DTL_CORE_SOURCES
    src/core/err.c
    src/core/endian.c
    src/core/buf.c
    src/core/arena.c
    src/core/hexdump.c
)

# format module: DTL container + TLV framing (decode side). Depends on core.
set(DTL_FORMAT_SOURCES
    src/format/crc.c
    src/format/container.c
    src/format/tlv.c
    src/format/render.c
)

# codec module: compression codecs + registry. Depends on core.
set(DTL_CODEC_SOURCES
    src/codec/store.c
    src/codec/rle.c
    src/codec/varint.c
    src/codec/lz77.c
    src/codec/dict.c
    src/codec/delta.c
    src/codec/base32.c
    src/codec/registry.c
)

# records module: typed DTL record parsers + registry. Depends on core (and the
# format/tlv.h struct). Depends on format so it can carry usage requirements.
set(DTL_RECORDS_SOURCES
    src/records/heartbeat.c
    src/records/geo.c
    src/records/battery.c
    src/records/firmware.c
    src/records/net.c
    src/records/sensor.c
    src/records/event.c
    src/records/log.c
    src/records/config.c
    src/records/keyref.c
    src/records/diag.c
    src/records/registry.c
)

# crypto module: keyed hash, KDF, keystore, redaction. Depends on records (the
# redaction pass operates on parsed records) and thus transitively on core.
set(DTL_CRYPTO_SOURCES
    src/crypto/hash.c
    src/crypto/kdf.c
    src/crypto/keystore.c
    src/crypto/redact.c
    src/crypto/build_key.c
)

# query module: filter DSL (lexer -> parser -> AST -> evaluator). Depends on
# records (the evaluator resolves fields against parsed records).
set(DTL_QUERY_SOURCES
    src/query/lex.c
    src/query/ast.c
    src/query/parse.c
    src/query/eval.c
    src/query/query.c
)

# writer module: the DTL encoder. Depends on codec (section compression) and
# crypto (hmac trailer); crypto carries records/format/core.
set(DTL_WRITER_SOURCES
    src/writer/writer.c
)

# report module: container reporting and transformation tools (walk pipeline,
# stats, index, export, validate, diff, merge, split). Depends on writer
# (merge/split re-encode) and query's dependencies.
set(DTL_REPORT_SOURCES
    src/report/walk.c
    src/report/stats.c
    src/report/index.c
    src/report/export.c
    src/report/validate.c
    src/report/diff.c
    src/report/merge.c
    src/report/split.c
    src/report/repack.c
    src/report/select.c
    src/report/import.c
    src/report/jimport.c
    src/report/timeline.c
    src/report/topk.c
    src/report/dedup.c
    src/report/sample.c
    src/report/sign.c
)

# stream module: incremental feed decoder + batching session. Depends on
# records (the session parses framed items) and thus on format/core.
set(DTL_STREAM_SOURCES
    src/stream/feed.c
    src/stream/session.c
    src/stream/reassemble.c
)

# batch module: deferred job queue over parsed records. Depends on records.
set(DTL_BATCH_SOURCES
    src/batch/queue.c
)

# index module: posting index + cursors. Depends on core only.
set(DTL_INDEX_SOURCES
    src/index/cursor.c
)

# pool module: fixed-block slab recycler. Depends on core (err) only.
set(DTL_POOL_SOURCES
    src/pool/slab.c
)

# net module: length-prefixed transport framing. Depends on core.
set(DTL_NET_SOURCES
    src/net/frame.c
    src/net/replay.c
)

# aead module: chunked authenticated encryption. Depends on crypto (hash).
set(DTL_AEAD_SOURCES
    src/aead/chunk.c
)

# io module: in-memory append log with replay. Depends on core (err).
set(DTL_IO_SOURCES
    src/io/journal.c
)

# graph module: record dependency DAG + toposort. Depends on core (err).
set(DTL_GRAPH_SOURCES
    src/graph/depgraph.c
)

# rewrite module: two-pass TLV stream editor. Depends on core (arena, endian).
set(DTL_REWRITE_SOURCES
    src/rewrite/tlvedit.c
)

# plan module: compaction plan-then-execute. Depends on core (arena).
set(DTL_PLAN_SOURCES
    src/plan/compact.c
)

# unpack module: dictionary-expansion decoder. Depends on core (arena, buf).
set(DTL_UNPACK_SOURCES
    src/unpack/dict.c
)

# matrix module: 2D telemetry grid parser + typed accessors. Depends on core.
set(DTL_MATRIX_SOURCES
    src/matrix/grid.c
)

# variant module: tagged-union value reader. Depends on core (buf, endian).
set(DTL_VARIANT_SOURCES
    src/variant/value.c
)

# ref module: reference-counted string interner. Depends on core (err).
set(DTL_REF_SOURCES
    src/ref/interner.c
)

# scope module: span tokenizer with a reused working buffer. Depends on core.
set(DTL_SCOPE_SOURCES
    src/scope/spans.c
)

# cstr module: length+NUL dual-framed string pool. Depends on core (buf).
set(DTL_CSTR_SOURCES
    src/cstr/pool.c
)

# delta module: signed-delta sample frame decoder. Depends on core (buf).
set(DTL_DELTA_SOURCES
    src/delta/frame.c
)

# mmapv module: record reader over a live, caller-owned buffer. Depends on core.
set(DTL_MMAPV_SOURCES
    src/mmapv/view.c
)

# align module: typed field reads at declared offsets. Depends on core (endian).
set(DTL_ALIGN_SOURCES
    src/align/read.c
)

# blit module: rectangular sub-region copy between grids. Depends on core (err).
set(DTL_BLIT_SOURCES
    src/blit/blit.c
)

# ringbuf module: growable byte ring buffer. Depends on core (err).
set(DTL_RINGBUF_SOURCES
    src/ringbuf/ring.c
)

# statem module: mode-switched record stream. Depends on core (buf, endian).
set(DTL_STATEM_SOURCES
    src/statem/proto.c
)

# seek module: seekable cursor with signed relative deltas. Depends on core.
set(DTL_SEEK_SOURCES
    src/seek/cursor.c
)

# cli module: subcommand implementations behind the `dtl` front end. Links the
# whole decode pipeline plus crypto (redaction/hmac) and query.
set(DTL_CLI_SOURCES
    src/cli/cli.c
)

# Warnings applied to every target.
set(DTL_WARN_FLAGS -Wall -Wextra)

# ---------------------------------------------------------------------------
# Build-time device-key injection.
#
# DTL_SEED (a build variable) is turned into a generated header dtl_seed.h by the
# host tool tools/make_key; crypto/build_key.c includes it so the device key is
# KDF(DTL_SEED) at runtime -- procedural, never a hardcoded constant. Changing
# DTL_SEED and reconfiguring regenerates the header and changes the key.
# ---------------------------------------------------------------------------
set(DTL_SEED "telemetry-forge-dev-seed-v1"
    CACHE STRING "Seed the device key is derived from (KDF input).")
set(DTL_GEN_DIR "${CMAKE_BINARY_DIR}/gen")
set(DTL_SEED_HEADER "${DTL_GEN_DIR}/dtl_seed.h")

# Host tool: links the KDF + hash sources directly (it cannot link the crypto
# library, which itself depends on the header this tool generates).
add_executable(dtl_make_key
    tools/make_key.c
    src/crypto/kdf.c
    src/crypto/hash.c
    src/core/endian.c)
target_include_directories(dtl_make_key PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(dtl_make_key PRIVATE ${DTL_WARN_FLAGS})

add_custom_command(
    OUTPUT "${DTL_SEED_HEADER}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${DTL_GEN_DIR}"
    COMMAND dtl_make_key "${DTL_SEED}" "${DTL_SEED_HEADER}"
    DEPENDS dtl_make_key
    COMMENT "Generating dtl_seed.h from DTL_SEED=\"${DTL_SEED}\""
    VERBATIM)
add_custom_target(dtl_gen_seed DEPENDS "${DTL_SEED_HEADER}")

# ---------------------------------------------------------------------------
# dtl_add_config(<suffix> COMPILE <flags...> LINK <flags...>)
#
# Produces, for one build configuration:
#   * static library  dtl_core<suffix>   from DTL_CORE_SOURCES
#   * smoke executable dtl_smoke<suffix>  from src/core/_smoke.c
#
# The three configurations described in the project spec map to:
#   suffix ""      -> config "dtl"       (release-ish, no sanitizer)
#   suffix "_asan" -> config "dtl_asan"  (ASan + UBSan)
#   suffix "_msan" -> config "dtl_msan"  (MSan with origin tracking)
#
# The src/ include root is attached as a PUBLIC usage requirement so it
# propagates to anything that links the core library (e.g. the smoke exe and
# future tests). Sanitizer flags are PUBLIC in both compile and link scope so
# consumers are instrumented and linked consistently with the library.
# ---------------------------------------------------------------------------
function(dtl_add_config suffix)
    cmake_parse_arguments(CFG "" "" "COMPILE;LINK" ${ARGN})

    set(core "dtl_core${suffix}")
    add_library(${core} STATIC ${DTL_CORE_SOURCES})
    target_include_directories(${core} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_options(${core} PUBLIC ${CFG_COMPILE})
    target_compile_options(${core} PRIVATE ${DTL_WARN_FLAGS})
    if(CFG_LINK)
        target_link_options(${core} PUBLIC ${CFG_LINK})
    endif()

    # format library for this config; usage requirements flow up from core.
    set(format "dtl_format${suffix}")
    add_library(${format} STATIC ${DTL_FORMAT_SOURCES})
    target_compile_options(${format} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${format} PUBLIC ${core})

    # core smoke exercises the core primitives directly.
    set(smoke "dtl_smoke${suffix}")
    add_executable(${smoke} src/core/_smoke.c)
    target_compile_options(${smoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${smoke} PRIVATE ${core})

    # format smoke parses hand-built containers and walks TLV streams.
    set(fsmoke "dtl_format_smoke${suffix}")
    add_executable(${fsmoke} src/format/_smoke.c)
    target_compile_options(${fsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${fsmoke} PRIVATE ${format})

    # codec library + smoke for this config.
    set(codec "dtl_codec${suffix}")
    add_library(${codec} STATIC ${DTL_CODEC_SOURCES})
    target_compile_options(${codec} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${codec} PUBLIC ${core})

    set(csmoke "dtl_codec_smoke${suffix}")
    add_executable(${csmoke} src/codec/_smoke.c)
    target_compile_options(${csmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${csmoke} PRIVATE ${codec})

    # records library + smoke for this config. Links format (for format/tlv.h)
    # which in turn carries core.
    set(records "dtl_records${suffix}")
    add_library(${records} STATIC ${DTL_RECORDS_SOURCES})
    target_compile_options(${records} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${records} PUBLIC ${format})

    set(rsmoke "dtl_records_smoke${suffix}")
    add_executable(${rsmoke} src/records/_smoke.c)
    target_compile_options(${rsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${rsmoke} PRIVATE ${records})

    # seek library + smoke for this config.
    set(seek "dtl_seek${suffix}")
    add_library(${seek} STATIC ${DTL_SEEK_SOURCES})
    target_compile_options(${seek} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${seek} PUBLIC ${core})

    set(sksmoke "dtl_seek_smoke${suffix}")
    add_executable(${sksmoke} src/seek/_smoke.c)
    target_compile_options(${sksmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${sksmoke} PRIVATE ${seek})

    # statem library + smoke for this config.
    set(statem "dtl_statem${suffix}")
    add_library(${statem} STATIC ${DTL_STATEM_SOURCES})
    target_compile_options(${statem} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${statem} PUBLIC ${core})

    set(stsmoke "dtl_statem_smoke${suffix}")
    add_executable(${stsmoke} src/statem/_smoke.c)
    target_compile_options(${stsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${stsmoke} PRIVATE ${statem})

    # ringbuf library + smoke for this config.
    set(ringbuf "dtl_ringbuf${suffix}")
    add_library(${ringbuf} STATIC ${DTL_RINGBUF_SOURCES})
    target_compile_options(${ringbuf} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${ringbuf} PUBLIC ${core})

    set(rbsmoke "dtl_ringbuf_smoke${suffix}")
    add_executable(${rbsmoke} src/ringbuf/_smoke.c)
    target_compile_options(${rbsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${rbsmoke} PRIVATE ${ringbuf})

    # blit library + smoke for this config.
    set(blit "dtl_blit${suffix}")
    add_library(${blit} STATIC ${DTL_BLIT_SOURCES})
    target_compile_options(${blit} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${blit} PUBLIC ${core})

    set(blsmoke "dtl_blit_smoke${suffix}")
    add_executable(${blsmoke} src/blit/_smoke.c)
    target_compile_options(${blsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${blsmoke} PRIVATE ${blit})

    # align library + smoke for this config.
    set(align "dtl_align${suffix}")
    add_library(${align} STATIC ${DTL_ALIGN_SOURCES})
    target_compile_options(${align} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${align} PUBLIC ${core})

    set(alsmoke "dtl_align_smoke${suffix}")
    add_executable(${alsmoke} src/align/_smoke.c)
    target_compile_options(${alsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${alsmoke} PRIVATE ${align})

    # mmapv library + smoke for this config.
    set(mmapv "dtl_mmapv${suffix}")
    add_library(${mmapv} STATIC ${DTL_MMAPV_SOURCES})
    target_compile_options(${mmapv} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${mmapv} PUBLIC ${core})

    set(mvsmoke "dtl_mmapv_smoke${suffix}")
    add_executable(${mvsmoke} src/mmapv/_smoke.c)
    target_compile_options(${mvsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${mvsmoke} PRIVATE ${mmapv})

    # delta library + smoke for this config.
    set(deltaf "dtl_deltaf${suffix}")
    add_library(${deltaf} STATIC ${DTL_DELTA_SOURCES})
    target_compile_options(${deltaf} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${deltaf} PUBLIC ${core})

    set(dfsmoke "dtl_delta_smoke${suffix}")
    add_executable(${dfsmoke} src/delta/_smoke.c)
    target_compile_options(${dfsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${dfsmoke} PRIVATE ${deltaf})

    # cstr library + smoke for this config.
    set(cstr "dtl_cstr${suffix}")
    add_library(${cstr} STATIC ${DTL_CSTR_SOURCES})
    target_compile_options(${cstr} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${cstr} PUBLIC ${core})

    set(cssmoke "dtl_cstr_smoke${suffix}")
    add_executable(${cssmoke} src/cstr/_smoke.c)
    target_compile_options(${cssmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${cssmoke} PRIVATE ${cstr})

    # scope library + smoke for this config.
    set(scope "dtl_scope${suffix}")
    add_library(${scope} STATIC ${DTL_SCOPE_SOURCES})
    target_compile_options(${scope} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${scope} PUBLIC ${core})

    set(scsmoke "dtl_scope_smoke${suffix}")
    add_executable(${scsmoke} src/scope/_smoke.c)
    target_compile_options(${scsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${scsmoke} PRIVATE ${scope})

    # ref library + smoke for this config.
    set(refi "dtl_refi${suffix}")
    add_library(${refi} STATIC ${DTL_REF_SOURCES})
    target_compile_options(${refi} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${refi} PUBLIC ${core})

    set(refsmoke "dtl_ref_smoke${suffix}")
    add_executable(${refsmoke} src/ref/_smoke.c)
    target_compile_options(${refsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${refsmoke} PRIVATE ${refi})

    # variant library + smoke for this config.
    set(variant "dtl_variant${suffix}")
    add_library(${variant} STATIC ${DTL_VARIANT_SOURCES})
    target_compile_options(${variant} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${variant} PUBLIC ${core})

    set(vasmoke "dtl_variant_smoke${suffix}")
    add_executable(${vasmoke} src/variant/_smoke.c)
    target_compile_options(${vasmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${vasmoke} PRIVATE ${variant})

    # matrix library + smoke for this config.
    set(matrix "dtl_matrix${suffix}")
    add_library(${matrix} STATIC ${DTL_MATRIX_SOURCES})
    target_compile_options(${matrix} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${matrix} PUBLIC ${core})

    set(mxsmoke "dtl_matrix_smoke${suffix}")
    add_executable(${mxsmoke} src/matrix/_smoke.c)
    target_compile_options(${mxsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${mxsmoke} PRIVATE ${matrix})

    # unpack library + smoke for this config.
    set(unpack "dtl_unpack${suffix}")
    add_library(${unpack} STATIC ${DTL_UNPACK_SOURCES})
    target_compile_options(${unpack} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${unpack} PUBLIC ${core})

    set(upsmoke "dtl_unpack_smoke${suffix}")
    add_executable(${upsmoke} src/unpack/_smoke.c)
    target_compile_options(${upsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${upsmoke} PRIVATE ${unpack})

    # plan library + smoke for this config.
    set(plan "dtl_plan${suffix}")
    add_library(${plan} STATIC ${DTL_PLAN_SOURCES})
    target_compile_options(${plan} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${plan} PUBLIC ${core})

    set(plsmoke "dtl_plan_smoke${suffix}")
    add_executable(${plsmoke} src/plan/_smoke.c)
    target_compile_options(${plsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${plsmoke} PRIVATE ${plan})

    # rewrite library + smoke for this config.
    set(rewrite "dtl_rewrite${suffix}")
    add_library(${rewrite} STATIC ${DTL_REWRITE_SOURCES})
    target_compile_options(${rewrite} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${rewrite} PUBLIC ${core})

    set(rwsmoke "dtl_rewrite_smoke${suffix}")
    add_executable(${rwsmoke} src/rewrite/_smoke.c)
    target_compile_options(${rwsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${rwsmoke} PRIVATE ${rewrite})

    # graph library + smoke for this config.
    set(graph "dtl_graph${suffix}")
    add_library(${graph} STATIC ${DTL_GRAPH_SOURCES})
    target_compile_options(${graph} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${graph} PUBLIC ${core})

    set(grsmoke "dtl_graph_smoke${suffix}")
    add_executable(${grsmoke} src/graph/_smoke.c)
    target_compile_options(${grsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${grsmoke} PRIVATE ${graph})

    # io library + smoke for this config.
    set(io "dtl_io${suffix}")
    add_library(${io} STATIC ${DTL_IO_SOURCES})
    target_compile_options(${io} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${io} PUBLIC ${core})

    set(iosmoke "dtl_io_smoke${suffix}")
    add_executable(${iosmoke} src/io/_smoke.c)
    target_compile_options(${iosmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${iosmoke} PRIVATE ${io})

    # aead library + smoke for this config. Links crypto for the keyed hash.
    set(aead "dtl_aead${suffix}")
    add_library(${aead} STATIC ${DTL_AEAD_SOURCES})
    target_compile_options(${aead} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${aead} PUBLIC ${crypto})

    set(aesmoke "dtl_aead_smoke${suffix}")
    add_executable(${aesmoke} src/aead/_smoke.c)
    target_compile_options(${aesmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${aesmoke} PRIVATE ${aead})

    # net library + smoke for this config.
    set(net "dtl_net${suffix}")
    add_library(${net} STATIC ${DTL_NET_SOURCES})
    target_compile_options(${net} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${net} PUBLIC ${core})

    set(nsmoke "dtl_net_smoke${suffix}")
    add_executable(${nsmoke} src/net/_smoke.c)
    target_compile_options(${nsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${nsmoke} PRIVATE ${net})

    # pool library + smoke for this config.
    set(pool "dtl_pool${suffix}")
    add_library(${pool} STATIC ${DTL_POOL_SOURCES})
    target_compile_options(${pool} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${pool} PUBLIC ${core})

    set(psmoke "dtl_pool_smoke${suffix}")
    add_executable(${psmoke} src/pool/_smoke.c)
    target_compile_options(${psmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${psmoke} PRIVATE ${pool})

    # index library + smoke for this config.
    set(pindex "dtl_pindex${suffix}")
    add_library(${pindex} STATIC ${DTL_INDEX_SOURCES})
    target_compile_options(${pindex} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${pindex} PUBLIC ${core})

    set(xsmoke "dtl_index_smoke${suffix}")
    add_executable(${xsmoke} src/index/_smoke.c)
    target_compile_options(${xsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${xsmoke} PRIVATE ${pindex})

    # batch library + smoke for this config.
    set(batch "dtl_batch${suffix}")
    add_library(${batch} STATIC ${DTL_BATCH_SOURCES})
    target_compile_options(${batch} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${batch} PUBLIC ${records})

    set(bsmoke "dtl_batch_smoke${suffix}")
    add_executable(${bsmoke} src/batch/_smoke.c)
    target_compile_options(${bsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${bsmoke} PRIVATE ${batch})

    # stream library + smoke for this config.
    set(stream "dtl_stream${suffix}")
    add_library(${stream} STATIC ${DTL_STREAM_SOURCES})
    target_compile_options(${stream} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${stream} PUBLIC ${records})

    set(ssmoke "dtl_stream_smoke${suffix}")
    add_executable(${ssmoke} src/stream/_smoke.c)
    target_compile_options(${ssmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${ssmoke} PRIVATE ${stream})

    # crypto library + smoke for this config. Links records (redaction operates
    # on parsed records), which carries format and core.
    set(crypto "dtl_crypto${suffix}")
    add_library(${crypto} STATIC ${DTL_CRYPTO_SOURCES})
    target_compile_options(${crypto} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${crypto} PUBLIC ${records})
    # build_key.c includes the generated dtl_seed.h; ensure it exists first.
    target_include_directories(${crypto} PRIVATE "${DTL_GEN_DIR}")
    add_dependencies(${crypto} dtl_gen_seed)

    set(cysmoke "dtl_crypto_smoke${suffix}")
    add_executable(${cysmoke} src/crypto/_smoke.c)
    target_compile_options(${cysmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${cysmoke} PRIVATE ${crypto})

    # query library + smoke for this config. Links records (the evaluator reads
    # parsed record fields), which carries format and core.
    set(query "dtl_query${suffix}")
    add_library(${query} STATIC ${DTL_QUERY_SOURCES})
    target_compile_options(${query} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${query} PUBLIC ${records})

    set(qsmoke "dtl_query_smoke${suffix}")
    add_executable(${qsmoke} src/query/_smoke.c)
    target_compile_options(${qsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${qsmoke} PRIVATE ${query})

    # writer library + round-trip smoke. Links codec and crypto; crypto carries
    # records/format/core, so the whole decode pipeline is available too.
    set(writer "dtl_writer${suffix}")
    add_library(${writer} STATIC ${DTL_WRITER_SOURCES})
    target_compile_options(${writer} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${writer} PUBLIC ${codec} ${crypto})

    set(wsmoke "dtl_writer_smoke${suffix}")
    add_executable(${wsmoke} src/writer/_smoke.c)
    target_compile_options(${wsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${wsmoke} PRIVATE ${writer})

    # report library + smoke for this config. Links writer (merge/split
    # re-encode records) which carries codec and crypto transitively.
    set(report "dtl_report${suffix}")
    add_library(${report} STATIC ${DTL_REPORT_SOURCES})
    target_compile_options(${report} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${report} PUBLIC ${writer} ${query})

    set(repsmoke "dtl_report_smoke${suffix}")
    add_executable(${repsmoke} src/report/_smoke.c)
    target_compile_options(${repsmoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${repsmoke} PRIVATE ${report})

    # cli library: the subcommand logic. Links query (carries records/format/
    # core) and crypto and codec so the whole pipeline is available, plus the
    # report tools exposed as subcommands.
    set(cli "dtl_cli${suffix}")
    add_library(${cli} STATIC ${DTL_CLI_SOURCES})
    target_compile_options(${cli} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${cli} PUBLIC ${query} ${codec} ${crypto} ${report})

    # The real `dtl` executable (and dtl_asan / dtl_msan variants).
    set(exe "dtl${suffix}")
    add_executable(${exe} src/cli/main.c)
    target_compile_options(${exe} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${exe} PRIVATE ${cli})

    # cli smoke: synthesizes files with the writer and drives the subcommands.
    set(clismoke "dtl_cli_smoke${suffix}")
    add_executable(${clismoke} src/cli/_smoke.c)
    target_compile_options(${clismoke} PRIVATE ${DTL_WARN_FLAGS})
    target_link_libraries(${clismoke} PRIVATE ${cli} ${writer})
endfunction()

# dtl        : -O2 -g, no sanitizer
dtl_add_config(""
    COMPILE -O2 -g)

# dtl_asan   : AddressSanitizer + UndefinedBehaviorSanitizer
dtl_add_config("_asan"
    COMPILE -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined
    LINK    -fsanitize=address,undefined)

# dtl_msan   : MemorySanitizer with full origin tracking
dtl_add_config("_msan"
    COMPILE -O1 -g -fno-omit-frame-pointer -fsanitize=memory -fsanitize-memory-track-origins=2
    LINK    -fsanitize=memory)

# ---------------------------------------------------------------------------
# tools/gen_corpus: procedural DTL input generator (host build, no sanitizer).
# Links the plain writer library, which carries the whole pipeline.
# ---------------------------------------------------------------------------
add_executable(dtl_gen_corpus tools/gen_corpus.c)
target_compile_options(dtl_gen_corpus PRIVATE ${DTL_WARN_FLAGS})
target_link_libraries(dtl_gen_corpus PRIVATE dtl_writer)

# ---------------------------------------------------------------------------
# Test registration: every per-module smoke binary runs under ctest, in all
# three configurations (plain, ASan+UBSan, MSan).
# ---------------------------------------------------------------------------
enable_testing()

foreach(cfg "" "_asan" "_msan")
    add_test(NAME core_smoke${cfg} COMMAND dtl_smoke${cfg})
    foreach(mod format codec records stream batch index pool net aead io graph rewrite plan unpack matrix variant ref scope cstr seek crypto query writer report cli)
        add_test(NAME ${mod}_smoke${cfg}
                 COMMAND dtl_${mod}_smoke${cfg})
    endforeach()
endforeach()
