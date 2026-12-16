#pragma once
#include <cstdint>

// Only the HID surface used by vibration.cpp, for native fault injection.
using Result = int32_t;
#define R_FAILED(result) ((result) != 0)
#define R_SUCCEEDED(result) ((result) == 0)
enum HidNpadIdType { HidNpadIdType_Handheld = 0x20 };
enum HidNpadStyleTag : uint32_t {
    HidNpadStyleTag_NpadFullKey = 1u << 0,
    HidNpadStyleTag_NpadHandheld = 1u << 1,
    HidNpadStyleTag_NpadJoyDual = 1u << 2,
    HidNpadStyleTag_NpadJoyLeft = 1u << 3,
    HidNpadStyleTag_NpadJoyRight = 1u << 4,
};
enum HidVibrationDeviceType { HidVibrationDeviceType_Unknown, HidVibrationDeviceType_LinearResonantActuator };
enum HidVibrationDevicePosition {
    HidVibrationDevicePosition_None, HidVibrationDevicePosition_Left, HidVibrationDevicePosition_Right,
};
struct HidVibrationDeviceHandle { int player = 0, slot = 0; };
struct HidVibrationDeviceInfo { uint32_t type, position; };
struct HidVibrationValue { float amp_low, freq_low, amp_high, freq_high; };
Result hidInitializeVibrationDevices(HidVibrationDeviceHandle *, int, HidNpadIdType, HidNpadStyleTag);
Result hidIsVibrationDeviceMounted(HidVibrationDeviceHandle, bool *);
Result hidGetVibrationDeviceInfo(HidVibrationDeviceHandle, HidVibrationDeviceInfo *);
Result hidSendVibrationValues(const HidVibrationDeviceHandle *, const HidVibrationValue *, int);
