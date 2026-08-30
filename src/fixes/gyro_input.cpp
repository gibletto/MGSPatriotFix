#include "stdafx.h"
#include "gyro_input.hpp"

#include "common.hpp"
#include "helper.hpp"
#include "logging.hpp"

#include <vector>

// Actions are resolved by a filter that takes the answer one device gave, and either returns it
// untouched or throws it away and returns the keyboard's instead - so only ever one device is heard.
// Answering for whichever device did respond turns that into either, and gyro mapped to the mouse
// can aim while the pad's buttons still work.
namespace
{
    std::vector<SafetyHookMid> gFilterHooks;

    // The predicate the filters ask, found by the word it reads rather than its shape alone, since
    // a compare against zero followed by a set is common enough to appear elsewhere.
    uint8_t* FindPredicate(uintptr_t deviceType)
    {
        for (uint8_t* at : Memory::FindMultiplePatternMatches(baseModule,
            "83 3D ?? ?? ?? ?? 00 0F 94 C0 C3"))
        {
            if (Memory::GetRipRelativeAddress(at, 2, 7) == deviceType)
            {
                return at;
            }
        }
        return nullptr;
    }
}

void GyroInput::Initialize()
{
    if (!bEnabled || !(eGameType & MGS4))
    {
        return;
    }

    // The accessor that returns the effective type names both words it reads, so the device type
    // comes from there rather than from an address of its own.
    uint8_t* effective = Memory::PatternScanUnique(baseModule,
        "8B 05 ?? ?? ?? ?? 83 F8 08 0F 44 05 ?? ?? ?? ?? C3",
        "MGS 4: Gyro Input - effective device type");
    if (effective == nullptr)
    {
        return;
    }

    const uintptr_t deviceType = Memory::GetRipRelativeAddress(effective + 9, 3, 7);
    uint8_t* predicate = FindPredicate(deviceType);
    if (predicate == nullptr)
    {
        spdlog::error("MGS 4: Gyro Input - could not find the predicate the filters ask.");
        return;
    }

    // Every call to it that skips to code returning the value it was handed. That shape is the
    // filter; the button and the axis variants differ only in how far the skip has to reach.
    size_t found = 0;
    for (const auto& [bytes, span] : Memory::ExecutableSections(baseModule))
    {
        for (size_t i = 0; i + 16 < span; ++i)
        {
            if (bytes[i] != 0xE8
                || reinterpret_cast<uintptr_t>(bytes + i + 5
                    + *reinterpret_cast<const int32_t*>(bytes + i + 1))
                    != reinterpret_cast<uintptr_t>(predicate))
            {
                continue;
            }

            uint8_t* test = bytes + i + 5;
            if (test[0] != 0x84 || test[1] != 0xC0)
            {
                continue;
            }

            uint8_t* landing = nullptr;
            if (test[2] == 0x0F && test[3] == 0x84)
            {
                landing = test + 8 + *reinterpret_cast<const int32_t*>(test + 4);
            }
            else if (test[2] == 0x74)
            {
                landing = test + 4 + *reinterpret_cast<const int8_t*>(test + 3);
            }
            else
            {
                continue;
            }

            // movzx eax, bl - it returns the answer it was handed, which is what marks the filter.
            if (!Memory::IsExecutable(landing) || landing[0] != 0x0F || landing[1] != 0xB6
                || landing[2] != 0xC3)
            {
                continue;
            }

            gFilterHooks.emplace_back(safetyhook::create_mid(test, [](SafetyHookContext& ctx)
            {
                // bl is the answer the other device gave. Keep it when it said yes, and only look
                // the other one up when it said nothing.
                if ((ctx.rbx & 0xFF) != 0)
                {
                    ctx.rax &= ~0xFFull;
                }
                else
                {
                    ctx.rax |= 1;
                }
            }));
            ++found;
        }
    }

    spdlog::info("MGS 4: Gyro Input - answering for either device at {} action lookups.", found);
}
