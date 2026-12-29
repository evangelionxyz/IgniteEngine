// Copyright (c) 2026 Evangelion Manuhutu

using Ignite.Core;
using static Ignite.Mathf;

namespace Ignite;

public static class Input
{
    public static bool IsKeyPressed(KeyCode keyCode) => CoreInternalCalls.Input_IsKeyPressed((uint)keyCode);
    public static bool IsKeyPressed(uint keyCode) => CoreInternalCalls.Input_IsKeyPressed(keyCode);
    public static bool IsActionPressed(string actionName) => CoreInternalCalls.Input_IsActionPressed(actionName);

    public static bool IsModifierPressed(ushort modCode) => CoreInternalCalls.Input_IsModifierPressed(modCode);

    public static bool IsMouseButtonPressed(MouseCode button) => CoreInternalCalls.Input_IsMouseButtonPressed((byte)button);

    public static Vector2 MousePosition
    {
        get
        {
            CoreInternalCalls.Input_GetMousePosition(out Vector2 result);
            return result;
        }
    }

    public static Vector2 MouseDelta
    {
        get
        {
            CoreInternalCalls.Input_GetMouseDelta(out Vector2 result);
            return result;
        }
    }

    public static Vector2 mousePosition => MousePosition;


    public static bool IsMouseOverUI => CoreInternalCalls.Input_IsMouseOverUI();

    public static bool WasKeyPressedThisFrame(KeyCode keyCode) => CoreInternalCalls.Input_WasKeyPressedThisFrame((uint)keyCode);
    public static bool WasKeyReleasedThisFrame(KeyCode keyCode) => CoreInternalCalls.Input_WasKeyReleasedThisFrame((uint)keyCode);
    public static bool WasMouseButtonPressedThisFrame(MouseCode button) => CoreInternalCalls.Input_WasMouseButtonPressedThisFrame((byte)button);
    public static bool WasMouseButtonReleasedThisFrame(MouseCode button) => CoreInternalCalls.Input_WasMouseButtonReleasedThisFrame((byte)button);
    public static float MouseWheelDelta => CoreInternalCalls.Input_GetMouseWheelDelta();
    public static bool IsGamepadButtonPressed(byte button) => CoreInternalCalls.Input_IsGamepadButtonPressed(button);
    public static float GetGamepadAxis(byte axis) => CoreInternalCalls.Input_GetGamepadAxis(axis);
    public static InputDeviceType ActiveDevice => (InputDeviceType)CoreInternalCalls.Input_GetActiveDeviceType();
    public static bool SetGamepadRumble(float lowFreq, float highFreq, uint durationMs) => CoreInternalCalls.Input_SetGamepadRumble(lowFreq, highFreq, durationMs);

    public static bool GetMouseButtonDown(int button)
    {
        MouseCode code = button switch
        {
            0 => MouseCode.Left,
            1 => MouseCode.Right,
            2 => MouseCode.Middle,
            _ => MouseCode.Left
        };
        return WasMouseButtonPressedThisFrame(code);
    }

    public static void SetMouseToCenter() => CoreInternalCalls.Input_SetMouseToCenter();
    public static void SetCursorMode(CursorMode mode) => CoreInternalCalls.Input_SetCursorMode((int)mode);
    public static CursorMode GetCursorMode() => (CursorMode)CoreInternalCalls.Input_GetCursorMode();
}

public enum CursorMode
{
    Normal = 0,
    Hidden = 1,
    Disabled = 2,
    Captured = 3
}

public enum MouseCode : byte
{
    Left = 1,
    Middle = 2,
    Right = 3
}

public enum KeyCode : uint
{
    Unknown = 0x00000000,
    Return = 0x0000000d,
    Escape = 0x0000001b,
    Backspace = 0x00000008,
    Tab = 0x00000009,
    Space = 0x00000020,
    Exclaim = 0x00000021,
    DoubleQuote = 0x00000022,
    Hash = 0x00000023,
    Dollar = 0x00000024,
    Percent = 0x00000025,
    Ampersand = 0x00000026,
    Apostrophe = 0x00000027,
    LeftParen = 0x00000028,
    RightParen = 0x00000029,
    Asterisk = 0x0000002a,
    Plus = 0x0000002b,
    Comma = 0x0000002c,
    Minus = 0x0000002d,
    Period = 0x0000002e,
    Slash = 0x0000002f,
    D0 = 0x00000030,
    D1 = 0x00000031,
    D2 = 0x00000032,
    D3 = 0x00000033,
    D4 = 0x00000034,
    D5 = 0x00000035,
    D6 = 0x00000036,
    D7 = 0x00000037,
    D8 = 0x00000038,
    D9 = 0x00000039,
    Colon = 0x0000003a,
    Semicolon = 0x0000003b,
    Less = 0x0000003c,
    Equals = 0x0000003d,
    Greater = 0x0000003e,
    Question = 0x0000003f,
    At = 0x00000040,
    LeftBracket = 0x0000005b,
    Backslash = 0x0000005c,
    RightBracket = 0x0000005d,
    Caret = 0x0000005e,
    Underscore = 0x0000005f,
    Grave = 0x00000060,
    A = 0x00000061,
    B = 0x00000062,
    C = 0x00000063,
    D = 0x00000064,
    E = 0x00000065,
    F = 0x00000066,
    G = 0x00000067,
    H = 0x00000068,
    I = 0x00000069,
    J = 0x0000006a,
    K = 0x0000006b,
    L = 0x0000006c,
    M = 0x0000006d,
    N = 0x0000006e,
    O = 0x0000006f,
    P = 0x00000070,
    Q = 0x00000071,
    R = 0x00000072,
    S = 0x00000073,
    T = 0x00000074,
    U = 0x00000075,
    V = 0x00000076,
    W = 0x00000077,
    X = 0x00000078,
    Y = 0x00000079,
    Z = 0x0000007a,
    LeftBrace = 0x0000007b,
    Pipe = 0x0000007c,
    RightBrace = 0x0000007d,
    Tilde = 0x0000007e,
    Delete = 0x0000007f,
    PlusMinus = 0x000000b1,

    CapsLock = 0x40000039,
    F1 = 0x4000003a,
    F2 = 0x4000003b,
    F3 = 0x4000003c,
    F4 = 0x4000003d,
    F5 = 0x4000003e,
    F6 = 0x4000003f,
    F7 = 0x40000040,
    F8 = 0x40000041,
    F9 = 0x40000042,
    F10 = 0x40000043,
    F11 = 0x40000044,
    F12 = 0x40000045,
    PrintScreen = 0x40000046,
    ScrollLock = 0x40000047,
    Pause = 0x40000048,
    Insert = 0x40000049,
    Home = 0x4000004a,
    PageUp = 0x4000004b,
    End = 0x4000004d,
    PageDown = 0x4000004e,
    Right = 0x4000004f,
    Left = 0x40000050,
    Down = 0x40000051,
    Up = 0x40000052,
    NumLockClear = 0x40000053,
    KPDivide = 0x40000054,
    KPMultiply = 0x40000055,
    KPMinus = 0x40000056,
    KPPlus = 0x40000057,
    KPEnter = 0x40000058,
    KP1 = 0x40000059,
    KP2 = 0x4000005a,
    KP3 = 0x4000005b,
    KP4 = 0x4000005c,
    KP5 = 0x4000005d,
    KP6 = 0x4000005e,
    KP7 = 0x4000005f,
    KP8 = 0x40000060,
    KP9 = 0x40000061,
    KP0 = 0x40000062,
    KPPeriod = 0x40000063,
    Application = 0x40000065,
    Power = 0x40000066,
    KPEquals = 0x40000067,
    F13 = 0x40000068,
    F14 = 0x40000069,
    F15 = 0x4000006a,
    F16 = 0x4000006b,
    F17 = 0x4000006c,
    F18 = 0x4000006d,
    F19 = 0x4000006e,
    F20 = 0x4000006f,
    F21 = 0x40000070,
    F22 = 0x40000071,
    F23 = 0x40000072,
    F24 = 0x40000073,
    Execute = 0x40000074,
    Help = 0x40000075,
    Menu = 0x40000076,
    Select = 0x40000077,
    Stop = 0x40000078,
    Again = 0x40000079,
    Undo = 0x4000007a,
    Cut = 0x4000007b,
    Copy = 0x4000007c,
    Paste = 0x4000007d,
    Find = 0x4000007e,
    Mute = 0x4000007f,
    VolumeUp = 0x40000080,
    VolumeDown = 0x40000081,

    KPComma = 0x40000085,
    KPEqualsAS400 = 0x40000086,
    AltErase = 0x40000099,
    SysReq = 0x4000009a,
    Cancel = 0x4000009b,
    Clear = 0x4000009c,
    Prior = 0x4000009d,
    Return2 = 0x4000009e,
    Separator = 0x4000009f,
    Out = 0x400000a0,
    Oper = 0x400000a1,
    ClearAgain = 0x400000a2,
    CRSel = 0x400000a3,
    ExSel = 0x400000a4,

    KP00 = 0x400000b0,
    KP000 = 0x400000b1,
    ThousandsSeparator = 0x400000b2,
    DecimalSeparator = 0x400000b3,
    CurrencyUnit = 0x400000b4,
    CurrencySubUnit = 0x400000b5,
    KPLeftParen = 0x400000b6,
    KPRightParen = 0x400000b7,
    KPLeftBrace = 0x400000b8,
    KPRightBrace = 0x400000b9,
    KPTab = 0x400000ba,
    KPBackspace = 0x400000bb,
    KPA = 0x400000bc,
    KPB = 0x400000bd,
    KPC = 0x400000be,
    KPD = 0x400000bf,
    KPE = 0x400000c0,
    KPF = 0x400000c1,
    KPXor = 0x400000c2,
    KPPower = 0x400000c3,
    KPPercent = 0x400000c4,
    KPLess = 0x400000c5,
    KPGreater = 0x400000c6,
    KPAmpersand = 0x400000c7,
    KPDblAmpersand = 0x400000c8,
    KPVerticalBar = 0x400000c9,
    KPDblVerticalBar = 0x400000ca,
    KPColon = 0x400000cb,
    KPHastag = 0x400000cc,
    KPSpace = 0x400000cd,
    KPAt = 0x400000ce,
    KPExclam = 0x400000cf,
    KPMemStore = 0x400000d0,
    KPMemRecall = 0x400000d1,
    KPMemClear = 0x400000d2,
    KPMemAdd = 0x400000d3,
    KPMemSubtract = 0x400000d4,
    KPMemMultiply = 0x400000d5,
    KPMemDivide = 0x400000d6,
    KPPlusMinus = 0x400000d7,
    KPClear = 0x400000d8,
    KPClearEntry = 0x400000d9,
    KPBinary = 0x400000da,
    KPOctal = 0x400000db,
    KPDecimal = 0x400000dc,
    KPHexadecimal = 0x400000dd,

    LeftControl = 0x400000e0,
    LeftShift = 0x400000e1,
    LeftAlt = 0x400000e2,
    LeftGUI = 0x400000e3,
    RightControl = 0x400000e4,
    RightShift = 0x400000e5,
    RightAlt = 0x400000e6,
    RightGUI = 0x400000e7,

    Mode = 0x40000101,
    Sleep = 0x40000102,
    Wake = 0x40000103,
    ChannelIncrement = 0x40000104,
    ChannelDecrement = 0x40000105,
    MediaPlay = 0x40000106,
    MediaPause = 0x40000107,
    MediaRecord = 0x40000108,
    MediaFastForward = 0x40000109,
    MediaRewind = 0x4000010a,
    MediaNextTrack = 0x4000010b,
    MediaPreviousTrack = 0x4000010c,
    MediaStop = 0x4000010d,
    MediaEject = 0x4000010e,
    MediaPlayPause = 0x4000010f,
    MediaSelect = 0x40000110,
    ACNew = 0x40000111,
    ACOpen = 0x40000112,
    ACClose = 0x40000113,
    ACExit = 0x40000114,
    ACSave = 0x40000115,
    ACPrint = 0x40000116,
    ACProperties = 0x40000117,
    ACSearch = 0x40000118,
    ACHome = 0x40000119,
    ACBack = 0x4000011a,
    ACForward = 0x4000011b,
    ACStop = 0x4000011c,
    ACRefresh = 0x4000011d,
    ACBookmarks = 0x4000011e,
    SoftLeft = 0x4000011f,
    SoftRight = 0x40000120,
    Call = 0x40000121,
    EndCall = 0x40000122,

    LeftTab = 0x20000001,
    Level5Shift = 0x20000002,
    MultiKeyCompose = 0x20000003,
    LMeta = 0x20000004,
    RMeta = 0x20000005,
    LHyper = 0x20000006,
    RHyper = 0x20000007,
}

public enum KeyMod : ushort
{
    None = 0x0000,
    LShift = 0x0001,
    RShift = 0x0002,
    Level5 = 0x0004,
    LControl = 0x0040,
    RControl = 0x0080,
    LAlt = 0x0100,
    RAlt = 0x0200,
    LGui = 0x0400,
    RGui = 0x0800,
    Num = 0x1000,
    Caps = 0x2000,
    Mode = 0x4000,
    Scroll = 0x8000,
    Control = LControl | RControl,
    Shift = LShift | RShift,
    Alt = LAlt | RAlt,
    Gui = LGui | RGui,
}
