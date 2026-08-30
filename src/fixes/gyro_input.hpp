#pragma once

// The game answers to one input device at a time, so mapping gyro to the mouse stops the pad
// responding. This lets either device answer.
namespace GyroInput
{
    inline bool bEnabled = false;

    void Initialize();
}
