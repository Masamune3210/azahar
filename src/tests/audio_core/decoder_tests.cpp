// Copyright 2019 Citra Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <cstring>
#include <catch2/catch_test_macros.hpp>
#include "audio_core/hle/aac_decoder.h"
#include "audio_fixures.h"
#include "core/core.h"
#include "core/memory.h"

TEST_CASE("DSP HLE AAC decoder shutdown", "[audio_core][aac]") {
    Core::System system;
    Memory::MemorySystem memory{system};
    AudioCore::HLE::AACDecoder decoder{memory};
    AudioCore::HLE::BinaryMessage request{};
    request.header.codec = AudioCore::HLE::DecoderCodec::DecodeAAC;
    request.header.cmd = AudioCore::HLE::DecoderCommand::Init;
    REQUIRE(decoder.ProcessRequest(request).header.result == AudioCore::HLE::ResultStatus::Success);

    request.header.cmd = AudioCore::HLE::DecoderCommand::Shutdown;
    request.data.fill(0x5A);
    const auto response = decoder.ProcessRequest(request);
    CHECK(response.header.codec == request.header.codec);
    CHECK(response.header.cmd == request.header.cmd);
    CHECK(response.header.result == AudioCore::HLE::ResultStatus::Success);
    CHECK(response.data == request.data);
    CHECK(decoder.ProcessRequest(request).header.result == AudioCore::HLE::ResultStatus::Success);

    auto* fcram = memory.GetFCRAMPointer(0);
    std::memcpy(fcram, fixure_buffer[0].data(), fixure_buffer_size);
    std::fill_n(fcram + 0x1000, 0x1000, 0x5A);
    std::fill_n(fcram + 0x4000, 0x1000, 0x5A);
    request.header.cmd = AudioCore::HLE::DecoderCommand::EncodeDecode;
    request.decode_aac_request = {};
    request.decode_aac_request.src_addr = Memory::FCRAM_PADDR;
    request.decode_aac_request.size = fixure_buffer_size;
    request.decode_aac_request.dst_addr_ch0 = Memory::FCRAM_PADDR + 0x1000;
    request.decode_aac_request.dst_addr_ch1 = Memory::FCRAM_PADDR + 0x4000;
    CHECK(decoder.ProcessRequest(request).header.result == AudioCore::HLE::ResultStatus::Error);
    CHECK(std::all_of(fcram + 0x1000, fcram + 0x2000, [](u8 b) { return b == 0x5A; }));
    CHECK(std::all_of(fcram + 0x4000, fcram + 0x5000, [](u8 b) { return b == 0x5A; }));

    request.header.cmd = AudioCore::HLE::DecoderCommand::Init;
    CHECK(decoder.ProcessRequest(request).header.result == AudioCore::HLE::ResultStatus::Success);
}

TEST_CASE("DSP HLE AAC state commands retain the request response", "[audio_core][aac]") {
    Core::System system;
    Memory::MemorySystem memory{system};
    AudioCore::HLE::AACDecoder decoder{memory};
    AudioCore::HLE::BinaryMessage request{};
    request.header.codec = AudioCore::HLE::DecoderCodec::DecodeAAC;
    request.decode_aac_state.state_addr = Memory::FCRAM_PADDR + 0x1000;
    request.decode_aac_state.unknown.fill(0x5A);

    for (const auto command :
         {AudioCore::HLE::DecoderCommand::SaveState, AudioCore::HLE::DecoderCommand::LoadState}) {
        request.header.cmd = command;
        const auto response = decoder.ProcessRequest(request);
        CHECK(response.header.codec == request.header.codec);
        CHECK(response.header.cmd == command);
        CHECK(response.header.result == AudioCore::HLE::ResultStatus::Success);
        CHECK(response.decode_aac_state.state_addr == request.decode_aac_state.state_addr);
        CHECK(response.decode_aac_state.unknown == request.decode_aac_state.unknown);
    }
}

#if defined(HAVE_MF) || defined(HAVE_FFMPEG)

#include <catch2/catch_test_macros.hpp>
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/memory.h"
#include "core/hle/kernel/process.h"
#include "core/hle/kernel/shared_page.h"
#include "core/memory.h"

#include "audio_core/hle/decoder.h"
#ifdef HAVE_MF
#include "audio_core/hle/wmf_decoder.h"
#elif HAVE_FFMPEG
#include "audio_core/hle/ffmpeg_decoder.h"
#endif
#include "audio_fixures.h"

TEST_CASE("DSP HLE Audio Decoder", "[audio_core]") {
    Core::System system;
    Memory::MemorySystem memory{system};
    SECTION("decoder should produce correct samples") {
        auto decoder =
#ifdef HAVE_MF
            std::make_unique<AudioCore::HLE::WMFDecoder>(memory);
#elif HAVE_FFMPEG
            std::make_unique<AudioCore::HLE::FFMPEGDecoder>(memory);
#endif
        AudioCore::HLE::BinaryMessage request{};

        request.header.codec = AudioCore::HLE::DecoderCodec::DecodeAAC;
        request.header.cmd = AudioCore::HLE::DecoderCommand::Init;
        // initialize decoder
        std::optional<AudioCore::HLE::BinaryMessage> response = decoder->ProcessRequest(request);

        request.header.cmd = AudioCore::HLE::DecoderCommand::EncodeDecode;
        u8* fcram = memory.GetFCRAMPointer(0);

        std::memcpy(fcram, fixure_buffer, fixure_buffer_size);
        request.decode_aac_request.src_addr = Memory::FCRAM_PADDR;
        request.decode_aac_request.dst_addr_ch0 = Memory::FCRAM_PADDR + 1024;
        request.decode_aac_request.dst_addr_ch1 = Memory::FCRAM_PADDR + 1048576; // 1 MB
        request.decode_aac_request.size = fixure_buffer_size;

        response = decoder->ProcessRequest(request);
        response = decoder->ProcessRequest(request);
        // remove this line
        request.decode_aac_request.src_addr = Memory::FCRAM_PADDR;
    }
}

#endif
