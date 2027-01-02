add_executable(tests
    common/bit_field.cpp
    common/configured_user_paths.cpp
    common/file_util.cpp
    common/param_package.cpp
    common/slot_vector.cpp
    common/vector_math.cpp
    core/core_timing.cpp
    core/file_sys/path_parser.cpp
    core/hle/kernel/hle_ipc.cpp
    core/hle/service/ac_config.cpp
    core/hle/service/ac_from_application.cpp
    core/hle/service/am_data_title_tickets.cpp
    core/hle/service/am_demo_launch.cpp
    core/hle/service/am_external_database.cpp
    core/hle/service/am_ticket_limits.cpp
    core/hle/service/am_twl_resource.cpp
    core/hle/service/apt_transition_lock.cpp
    core/hle/service/frd_account.cpp
    core/hle/service/gsp_lcd.cpp
    core/hle/service/ndm_default_daemons.cpp
    core/hle/service/ndm_exclusive_state.cpp
    core/hle/service/srv_notifications.cpp
    core/hw/ecc.cpp
    core/memory/memory.cpp
    core/memory/vm_manager.cpp
    precompiled_headers.h
    audio_core/hle/hle.cpp
    audio_core/hle/source.cpp
    audio_core/lle/lle.cpp
    audio_core/audio_fixures.h
    audio_core/decoder_tests.cpp
    video_core/pica_types.cpp
    video_core/shader.cpp
    audio_core/merryhime_3ds_audio/merry_audio/merry_audio.cpp
    audio_core/merryhime_3ds_audio/merry_audio/merry_audio.h
    audio_core/merryhime_3ds_audio/merry_audio/service_fixture.cpp
    audio_core/merryhime_3ds_audio/merry_audio/service_fixture.h
    audio_core/merryhime_3ds_audio/audio_test_biquad_filter.cpp
)

if (ENABLE_QT)
    target_sources(tests PRIVATE frontend/save_storage_migration.cpp)
    target_link_libraries(tests PRIVATE Qt6::Core)
endif()

create_target_directory_groups(tests)

if (BSD STREQUAL "NetBSD")
    include(DisablePaxMprotect)
    disable_pax_mprotect(tests)
endif()

target_link_libraries(tests PRIVATE citra_common citra_core video_core audio_core)
target_link_libraries(tests PRIVATE ${PLATFORM_LIBRARIES} catch2 cryptopp nihstro-headers Threads::Threads)

if ("x86_64" IN_LIST ARCHITECTURE OR "arm64" IN_LIST ARCHITECTURE)
    target_link_libraries(tests PRIVATE dynarmic)
endif()

if (ENABLE_LIBRETRO)
    target_sources(tests PRIVATE citra_libretro/video_views.cpp)
    target_link_libraries(tests PRIVATE $<TARGET_OBJECTS:citra_libretro_common> libretro)
    if (ENABLE_OPENGL)
        # citra_libretro/emu_window/libretro_window.h includes the GL headers.
        target_link_libraries(tests PRIVATE glad)
    endif()
endif()

add_test(NAME tests COMMAND tests)
if(NOT ANDROID AND (CMAKE_SYSTEM_NAME STREQUAL CMAKE_HOST_SYSTEM_NAME))
    catch_discover_tests(tests)
endif()


if (CITRA_USE_PRECOMPILED_HEADERS)
    target_precompile_headers(tests PRIVATE precompiled_headers.h)
endif()

# Bundle in-place on MSVC so dependencies can be resolved by builds.
if (MSVC)
    include(BundleTarget)
    bundle_target_in_place(tests)
endif()
