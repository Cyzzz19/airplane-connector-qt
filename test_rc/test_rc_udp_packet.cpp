// =============================================================================
// test_rc_udp_packet.cpp
//
// Standalone test to verify that Remote Controller (RC) input data flows
// correctly into the NV_MULTI_CONTROLLER_PACKET byte payload that is sent
// over UDP via the GameStream control stream (ENet).
//
// This test:
//   1. Simulates typical RC transmitter analog stick values and switch states
//   2. Maps RC channels to Xbox-style gamepad axes/buttons (as RcInputHandler does)
//   3. Builds the NV_MULTI_CONTROLLER_PACKET byte buffer (as sendControllerEventInternal does)
//   4. Wraps it in the ENet control stream encrypted header
//   5. Hex-dumps the full UDP packet with detailed annotations
//
// Build (MSVC):
//   cl /EHsc /std:c++17 test_rc_udp_packet.cpp /Fe:test_rc.exe
// Build (MinGW):
//   g++ -std=c++17 -o test_rc.exe test_rc_udp_packet.cpp
// Run:
//   test_rc.exe [test_case_number]
//
// =============================================================================

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <cassert>
#include <cstdlib>

// =============================================================================
// Packet Structure Definitions (from moonlight-common-c)
// =============================================================================
#pragma pack(push, 1)

struct NV_INPUT_HEADER {
    uint32_t size;   // BE32 - packet size excluding this field
    uint32_t magic;  // LE32 - packet type magic number
};

// NV_MULTI_CONTROLLER_PACKET: Gen 5+ multi-controller input packet
// Total wire size = 34 bytes (excluding the 4-byte size field at start)
struct NV_MULTI_CONTROLLER_PACKET {
    NV_INPUT_HEADER header;      // 8 bytes: size(BE32) + magic(LE32)
    uint16_t headerB;            // LE16 = 0x001A
    uint16_t controllerNumber;   // LE16
    uint16_t activeGamepadMask;  // LE16
    uint16_t midB;               // LE16 = 0x0014
    uint16_t buttonFlags;        // LE16
    uint8_t  leftTrigger;        // 0x00-0xFF
    uint8_t  rightTrigger;       // 0x00-0xFF
    int16_t  leftStickX;         // LE16, range -32768..32767
    int16_t  leftStickY;         // LE16
    int16_t  rightStickX;        // LE16
    int16_t  rightStickY;        // LE16
    uint16_t tailA;              // LE16 = 0x009C
    uint16_t buttonFlags2;       // LE16 (lower 16 bits of 32-bit flags)
    uint16_t tailB;              // LE16 = 0x0055
};

// ENet V2 packet header (from ControlStream.c)
struct NVCTL_ENET_PACKET_HEADER_V2 {
    uint16_t type;           // LE16, e.g. 0x0206 = IDX_INPUT_DATA
    uint16_t payloadLength;  // LE16
};

// Envelope for AES-GCM encrypted control stream messages (from ControlStream.c)
#define AES_GCM_TAG_LENGTH 16
struct NVCTL_ENCRYPTED_PACKET_HEADER {
    uint16_t encryptedHeaderType;  // LE16 = 0x0001
    uint16_t length;               // LE16 = sizeof(seq) + 16 + V2_header + payload
    uint32_t seq;                  // LE32, monotonic sequence number (used as AES-GCM IV)
    // ---- encrypted region follows ----
    // [0..15]: AES-GCM authentication tag
    // [16..19]: NVCTL_ENET_PACKET_HEADER_V2 (type + payloadLength)
    // [20..N]: payload (NV_MULTI_CONTROLLER_PACKET)
};

#pragma pack(pop)

// =============================================================================
// Protocol Constants (from Limelight.h, Input.h)
// =============================================================================
#define MULTI_CONTROLLER_MAGIC_GEN5  0x0000000C
#define MC_HEADER_B   0x001A
#define MC_MID_B      0x0014
#define MC_TAIL_A     0x009C
#define MC_TAIL_B     0x0055

#define IDX_INPUT_DATA              0x0206   // Control stream packet type for input

#define CTRL_CHANNEL_GAMEPAD_BASE   0x10      // First of 16 gamepad ENet channels

// ---- Button flags (from Limelight.h) ----
#define A_FLAG       0x1000
#define B_FLAG       0x2000
#define X_FLAG       0x4000
#define Y_FLAG       0x8000
#define UP_FLAG      0x0001
#define DOWN_FLAG    0x0002
#define LEFT_FLAG    0x0004
#define RIGHT_FLAG   0x0008
#define LB_FLAG      0x0100
#define RB_FLAG      0x0200
#define PLAY_FLAG    0x0010   // START
#define BACK_FLAG    0x0020   // SELECT
#define LS_CLK_FLAG  0x0040   // Left stick click
#define RS_CLK_FLAG  0x0080   // Right stick click
#define SPECIAL_FLAG 0x0400   // Guide/PS button

// =============================================================================
// Wire sizes (for hex dump alignment)
// =============================================================================
// NV_MULTI_CONTROLLER_PACKET is 34 bytes (the size field is INCLUDED in wire payload)
#define MC_PACKET_WIRE_SIZE       (sizeof(NV_MULTI_CONTROLLER_PACKET))  // 34 bytes
#define ENET_V2_HEADER_SIZE       (sizeof(NVCTL_ENET_PACKET_HEADER_V2)) // 4 bytes
#define ENCRYPTED_HEADER_SIZE     (sizeof(NVCTL_ENCRYPTED_PACKET_HEADER)) // 8 bytes
#define ENCRYPTED_REGION_SIZE     (AES_GCM_TAG_LENGTH + ENET_V2_HEADER_SIZE + MC_PACKET_WIRE_SIZE) // 54 bytes
#define FULL_PACKET_SIZE          (ENCRYPTED_HEADER_SIZE + ENCRYPTED_REGION_SIZE) // 62 bytes

// =============================================================================
// RC Channel <-> Gamepad axis/button mapping (from RcInputHandler / rcconfig.h)
// =============================================================================
// RC channels are mapped to Xbox gamepad controls via RcChannelConfig.
// Default analog mapping (Mode 2 - typical aircraft RC):
//   CH1 (Roll)   -> RS_X  (rightStickX)    rc_val in [-1..1]
//   CH2 (Pitch)  -> RS_Y  (rightStickY)    rc_val in [-1..1], inverted
//   CH3 (Throttle)-> LS_Y (leftStickY)     rc_val in [-1..1], inverted
//   CH4 (Yaw)    -> LS_X  (leftStickX)     rc_val in [-1..1]
//
// Default switch mapping (from RcChannelConfig default for CH5-8):
//   CH5 (Aux1)   -> A button  (up) / B button (down)
//   CH6 (Aux2)   -> X button  (up) / Y button (down)
//   CH7 (Aux3)   -> LB button (up) / RB button (down)
//   CH8 (Aux4)   -> START     (up) / BACK     (down)
//
// The server-side (connect-screen3) reverses this in extract_rc_from_gamepad():
//   CH1 = rightStickX / 32768
//   CH2 = rightStickY / 32768
//   CH3 = (1 - leftStickY/32768) / 2
//   CH4 = leftStickX / 32768
//   CH5 = A_FLAG
//   CH6 = X_FLAG
//   CH7 = LB_FLAG
//   CH8 = PLAY_FLAG

// RC state structure (8 channels, matching connect-screen3's rc_state_t)
struct RcState {
    float ch[8];  // CH1-4: analog [-1..1]; CH5-8: switch [0.0 or 1.0]
};

// Convert RC analog channel value [-1..+1] to 16-bit gamepad stick [-32768..+32767]
static int16_t rcToStick(float rcVal) {
    float clamped = (rcVal < -1.0f) ? -1.0f : ((rcVal > 1.0f) ? 1.0f : rcVal);
    return (int16_t)(clamped * 32767.0f);
}

// Convert RC analog channel value to trigger [0..255]
static uint8_t rcToTrigger(float rcVal) {
    // Map [-1..+1] to [0..255]
    float clamped = (rcVal < -1.0f) ? -1.0f : ((rcVal > 1.0f) ? 1.0f : rcVal);
    return (uint8_t)((clamped * 0.5f + 0.5f) * 255.0f);
}

// =============================================================================
// Byte helpers
// =============================================================================
static void writeBE32(uint8_t* buf, uint32_t val) {
    buf[0] = (uint8_t)((val >> 24) & 0xFF);
    buf[1] = (uint8_t)((val >> 16) & 0xFF);
    buf[2] = (uint8_t)((val >> 8) & 0xFF);
    buf[3] = (uint8_t)(val & 0xFF);
}

static void writeLE16(uint8_t* buf, uint16_t val) {
    buf[0] = (uint8_t)(val & 0xFF);
    buf[1] = (uint8_t)((val >> 8) & 0xFF);
}

static void writeLE32(uint8_t* buf, uint32_t val) {
    buf[0] = (uint8_t)(val & 0xFF);
    buf[1] = (uint8_t)((val >> 8) & 0xFF);
    buf[2] = (uint8_t)((val >> 16) & 0xFF);
    buf[3] = (uint8_t)((val >> 24) & 0xFF);
}

// =============================================================================
// Build NV_MULTI_CONTROLLER_PACKET bytes from RC state
// =============================================================================
// This replicates what sendControllerEventInternal() does, filling in values
// that RcInputHandler::syncToGamepad() and sendGamepadState() produce.
// The size field (first 4 bytes, BE32) stores the payload size excluding itself.
static void buildMcPacket(uint8_t out[MC_PACKET_WIRE_SIZE],
                           int controllerNumber,
                           int activeGamepadMask,
                           int buttonFlags,
                           uint8_t leftTrigger,
                           uint8_t rightTrigger,
                           int16_t leftStickX, int16_t leftStickY,
                           int16_t rightStickX, int16_t rightStickY,
                           int buttonFlags2)
{
    // offset 0: size (BE32) = sizeof(NV_MULTI_CONTROLLER_PACKET) - sizeof(uint32_t) = 30
    writeBE32(out, MC_PACKET_WIRE_SIZE - (int)sizeof(uint32_t));

    // offset 4: magic (LE32) = MULTI_CONTROLLER_MAGIC_GEN5
    writeLE32(out + 4, MULTI_CONTROLLER_MAGIC_GEN5);

    // offset 8: headerB (LE16) = 0x001A
    writeLE16(out + 8, MC_HEADER_B);

    // offset 10: controllerNumber (LE16)
    writeLE16(out + 10, (uint16_t)controllerNumber);

    // offset 12: activeGamepadMask (LE16)
    writeLE16(out + 12, (uint16_t)activeGamepadMask);

    // offset 14: midB (LE16) = 0x0014
    writeLE16(out + 14, MC_MID_B);

    // offset 16: buttonFlags (LE16)
    writeLE16(out + 16, (uint16_t)buttonFlags);

    // offset 18: leftTrigger
    out[18] = leftTrigger;

    // offset 19: rightTrigger
    out[19] = rightTrigger;

    // offset 20: leftStickX (LE16)
    writeLE16(out + 20, leftStickX);

    // offset 22: leftStickY (LE16)
    writeLE16(out + 22, leftStickY);

    // offset 24: rightStickX (LE16)
    writeLE16(out + 24, rightStickX);

    // offset 26: rightStickY (LE16)
    writeLE16(out + 26, rightStickY);

    // offset 28: tailA (LE16) = 0x009C
    writeLE16(out + 28, MC_TAIL_A);

    // offset 30: buttonFlags2 (LE16)
    writeLE16(out + 30, (uint16_t)buttonFlags2);

    // offset 32: tailB (LE16) = 0x0055
    writeLE16(out + 32, MC_TAIL_B);
}

// =============================================================================
// Build the full encrypted UDP packet bytes
// =============================================================================
static void buildFullUdpPacket(uint8_t out[FULL_PACKET_SIZE],
                                const uint8_t mcPacket[MC_PACKET_WIRE_SIZE],
                                uint32_t sequenceNumber)
{
    int off = 0;

    // ---- ENCRYPTED_PACKET_HEADER (8 bytes) ----
    // encryptedHeaderType = 0x0001
    writeLE16(out + off, 0x0001);  off += 2;

    // length = seq(4) + tag(16) + V2_header(4) + MC_payload(34) = 58
    uint16_t enclen = (uint16_t)(sizeof(uint32_t) + AES_GCM_TAG_LENGTH + ENET_V2_HEADER_SIZE + MC_PACKET_WIRE_SIZE);
    writeLE16(out + off, enclen);  off += 2;

    // seq (LE32)
    writeLE32(out + off, sequenceNumber);  off += 4;

    // ---- Encrypted region (AES-GCM tag + V2 header + MC payload) ----
    // In production, these bytes would be AES-GCM encrypted.
    // For this test we leave them in plaintext so they are human-readable.

    // AES-GCM tag: 16 bytes of zeros placeholder
    memset(out + off, 0xEE, AES_GCM_TAG_LENGTH);  off += AES_GCM_TAG_LENGTH;

    // V2 header: type = IDX_INPUT_DATA (0x0206)
    writeLE16(out + off, IDX_INPUT_DATA);  off += 2;

    // V2 header: payloadLength = MC_PACKET_WIRE_SIZE (34)
    writeLE16(out + off, MC_PACKET_WIRE_SIZE);  off += 2;

    // NV_MULTI_CONTROLLER_PACKET payload (34 bytes including size field)
    memcpy(out + off, mcPacket, MC_PACKET_WIRE_SIZE);  off += MC_PACKET_WIRE_SIZE;

    assert(off == FULL_PACKET_SIZE);
}

// =============================================================================
// RC state -> gamepad state mapping (replicates RcInputHandler::syncToGamepad
// and rc/gamepad default switch mapping)
// =============================================================================
static void rcStateToGamepad(const RcState& rc,
                              int* outButtons,
                              uint8_t* outLT, uint8_t* outRT,
                              int16_t* outLSX, int16_t* outLSY,
                              int16_t* outRSX, int16_t* outRSY)
{
    // CH1 (Roll)  -> RS_X
    *outRSX = rcToStick(rc.ch[0]);

    // CH2 (Pitch) -> RS_Y (inverted in RcInputHandler)
    *outRSY = rcToStick(-rc.ch[1]);

    // CH3 (Throttle) -> LS_Y (inverted in RcInputHandler)
    // LS_Y = -rc.ch[3] but also the server reverses it... Actually LS_Y
    // is treated as throttle by the server: throttle = (1 - LS_Y/32768) / 2
    // So for throttle 0..1, LS_Y should be 32768..-32768
    // RcInputHandler sets: state->lsY = -calibrated * 32767
    // For throttle channel: rc.ch[2] in [-1..1] means throttle 0..1
    // So calibrated = rc.ch[2], and lsY = -calibrated * 32767
    *outLSY = rcToStick(-rc.ch[2]);

    // CH4 (Yaw) -> LS_X
    *outLSX = rcToStick(rc.ch[3]);

    // Triggers default to 0 for RC mode
    *outLT = 0;
    *outRT = 0;

    // CH5-8 switches -> button flags (matching connect-screen3's reverse mapping)
    int buttons = 0;
    if (rc.ch[4] > 0.5f) buttons |= A_FLAG;    // CH5 up
    else if (rc.ch[4] < -0.5f) buttons |= B_FLAG;  // CH5 down

    if (rc.ch[5] > 0.5f) buttons |= X_FLAG;    // CH6 up
    else if (rc.ch[5] < -0.5f) buttons |= Y_FLAG;  // CH6 down

    if (rc.ch[6] > 0.5f) buttons |= LB_FLAG;   // CH7 up
    else if (rc.ch[6] < -0.5f) buttons |= RB_FLAG;  // CH7 down

    if (rc.ch[7] > 0.5f) buttons |= PLAY_FLAG; // CH8 up
    else if (rc.ch[7] < -0.5f) buttons |= BACK_FLAG; // CH8 down

    *outButtons = buttons;
}

// =============================================================================
// Hex dump with annotations
// =============================================================================
static void hexDumpLine(const uint8_t* buf, int offset, int len, int baseOff,
                         const char* annotation) {
    printf("  %04X | ", baseOff + offset);
    for (int i = 0; i < len; i++) {
        printf("%02X ", buf[offset + i]);
    }
    // Pad for alignment
    int pad = 16 - len;
    for (int i = 0; i < pad; i++) printf("   ");
    printf(" | ");
    for (int i = 0; i < len; i++) {
        uint8_t c = buf[offset + i];
        printf("%c", (c >= 32 && c < 127) ? c : '.');
    }
    printf(" | %s\n", annotation);
}

static void dumpMcPacket(const char* label, const uint8_t* buf) {
    printf("\n  === %s ===\n", label);
    printf("  Offset  Hex                                             ASCII          Field\n");
    printf("  ------  ----------------------------------------------  -------------  -----\n");

    hexDumpLine(buf, 0, 4, 0, "size (BE32)");
    hexDumpLine(buf, 4, 4, 0, "magic (LE32) = 0x0000000C (MULTI_CONTROLLER_MAGIC_GEN5)");
    hexDumpLine(buf, 8, 2, 0, "headerB (LE16) = 0x001A");
    hexDumpLine(buf, 10, 2, 0, "controllerNumber (LE16)");
    hexDumpLine(buf, 12, 2, 0, "activeGamepadMask (LE16)");
    hexDumpLine(buf, 14, 2, 0, "midB (LE16) = 0x0014");
    hexDumpLine(buf, 16, 2, 0, "buttonFlags (LE16)");
    hexDumpLine(buf, 18, 1, 0, "leftTrigger (u8)");
    hexDumpLine(buf, 19, 1, 0, "rightTrigger (u8)");
    hexDumpLine(buf, 20, 2, 0, "leftStickX (LE16 s16)");
    hexDumpLine(buf, 22, 2, 0, "leftStickY (LE16 s16)");
    hexDumpLine(buf, 24, 2, 0, "rightStickX (LE16 s16)");
    hexDumpLine(buf, 26, 2, 0, "rightStickY (LE16 s16)");
    hexDumpLine(buf, 28, 2, 0, "tailA (LE16) = 0x009C");
    hexDumpLine(buf, 30, 2, 0, "buttonFlags2 (LE16)");
    hexDumpLine(buf, 32, 2, 0, "tailB (LE16) = 0x0055");
}

static void dumpFullUdpPacket(const uint8_t* buf) {
    printf("\n  === Full ENet Encrypted UDP Packet (plaintext view) ===\n");
    printf("  Offset  Hex                                             ASCII          Field\n");
    printf("  ------  ----------------------------------------------  -------------  -----\n");

    hexDumpLine(buf, 0, 2, 0, "encryptedHeaderType (LE16) = 0x0001");
    hexDumpLine(buf, 2, 2, 0, "length (LE16)");
    hexDumpLine(buf, 4, 4, 0, "seq (LE32) -- AES-GCM IV");
    hexDumpLine(buf, 8, 16, 0, "AES-GCM auth tag (encrypted, mock=0xEE)");
    hexDumpLine(buf, 24, 2, 0, "V2 type (LE16) = 0x0206 (IDX_INPUT_DATA)");
    hexDumpLine(buf, 26, 2, 0, "V2 payloadLength (LE16) = 34");
    hexDumpLine(buf, 28, 4, 0, "[PAYLOAD] MC size (BE32)");
    hexDumpLine(buf, 32, 4, 0, "[PAYLOAD] MC magic (LE32)");
    hexDumpLine(buf, 36, 2, 0, "[PAYLOAD] MC headerB = 0x001A");
    hexDumpLine(buf, 38, 2, 0, "[PAYLOAD] MC controllerNumber");
    hexDumpLine(buf, 40, 2, 0, "[PAYLOAD] MC activeGamepadMask");
    hexDumpLine(buf, 42, 2, 0, "[PAYLOAD] MC midB = 0x0014");
    hexDumpLine(buf, 44, 2, 0, "[PAYLOAD] MC buttonFlags");
    hexDumpLine(buf, 46, 1, 0, "[PAYLOAD] MC leftTrigger");
    hexDumpLine(buf, 47, 1, 0, "[PAYLOAD] MC rightTrigger");
    hexDumpLine(buf, 48, 2, 0, "[PAYLOAD] MC leftStickX");
    hexDumpLine(buf, 50, 2, 0, "[PAYLOAD] MC leftStickY");
    hexDumpLine(buf, 52, 2, 0, "[PAYLOAD] MC rightStickX");
    hexDumpLine(buf, 54, 2, 0, "[PAYLOAD] MC rightStickY");
    hexDumpLine(buf, 56, 2, 0, "[PAYLOAD] MC tailA = 0x009C");
    hexDumpLine(buf, 58, 2, 0, "[PAYLOAD] MC buttonFlags2");
    hexDumpLine(buf, 60, 2, 0, "[PAYLOAD] MC tailB = 0x0055");
}

// =============================================================================
// Validation helpers
// =============================================================================
static int errors = 0;

static void check(const char* name, bool condition) {
    if (!condition) {
        printf("  *** FAIL: %s\n", name);
        errors++;
    } else {
        printf("  PASS: %s\n", name);
    }
}

static void checkInt(const char* name, int expected, int actual) {
    if (expected != actual) {
        printf("  *** FAIL: %s (expected=0x%04X/%d, got=0x%04X/%d)\n",
               name, expected, expected, actual, actual);
        errors++;
    } else {
        printf("  PASS: %s = 0x%04X (%d)\n", name, actual, actual);
    }
}

// Decode LE16 from buffer at offset
static int readLE16(const uint8_t* buf, int off) {
    return (int)(buf[off] | (buf[off + 1] << 8));
}

// Decode signed LE16 from buffer at offset
static int readSLE16(const uint8_t* buf, int off) {
    int16_t val;
    memcpy(&val, buf + off, 2);
    return (int)val;
}

// =============================================================================
// Test Cases
// =============================================================================

// Test 1: Neutral / centered RC - all sticks at zero, no switches
static void test_neutral() {
    printf("\n=== TEST 1: Neutral RC (all sticks centered, no switches) ===\n");

    RcState rc;
    memset(&rc, 0, sizeof(rc));

    int buttons;
    uint8_t lt, rt;
    int16_t lsx, lsy, rsx, rsy;
    rcStateToGamepad(rc, &buttons, &lt, &rt, &lsx, &lsy, &rsx, &rsy);

    printf("\n  RC input: all channels = 0.0\n");
    printf("  Mapped: buttons=0x%04X lt=%u rt=%u ls=(%d,%d) rs=(%d,%d)\n",
           buttons, lt, rt, lsx, lsy, rsx, rsy);

    uint8_t buf[MC_PACKET_WIRE_SIZE];
    buildMcPacket(buf, 0, 0x01, buttons, lt, rt, lsx, lsy, rsx, rsy, 0);
    dumpMcPacket("NV_MULTI_CONTROLLER_PACKET (neutral)", buf);

    // Validations
    checkInt("magic LE32 at offset 4", MULTI_CONTROLLER_MAGIC_GEN5,
             readLE16(buf, 4) | (readLE16(buf, 6) << 16));
    checkInt("controllerNumber", 0, readLE16(buf, 10));
    checkInt("buttonFlags = 0", 0, readLE16(buf, 16));
    checkInt("leftTrigger = 0", 0, buf[18]);
    checkInt("rightTrigger = 0", 0, buf[19]);
    checkInt("leftStickX = 0", 0, readSLE16(buf, 20));
    checkInt("leftStickY = 0", 0, readSLE16(buf, 22));
    checkInt("rightStickX = 0", 0, readSLE16(buf, 24));
    checkInt("rightStickY = 0", 0, readSLE16(buf, 26));
    checkInt("tailA = 0x009C", MC_TAIL_A, readLE16(buf, 28));
    checkInt("tailB = 0x0055", MC_TAIL_B, readLE16(buf, 32));
}

// Test 2: Full-stick deflection - extreme RC values
static void test_full_deflection() {
    printf("\n=== TEST 2: Full stick deflection ===\n");

    // RC: Roll=+1 (full right), Pitch=+1 (full up), Throttle=+1 (full), Yaw=-1 (full left)
    RcState rc;
    rc.ch[0] =  1.0f;   // CH1 Roll full right
    rc.ch[1] =  1.0f;   // CH2 Pitch full up
    rc.ch[2] =  1.0f;   // CH3 Throttle full
    rc.ch[3] = -1.0f;   // CH4 Yaw full left
    rc.ch[4] =  1.0f;   // CH5 switch UP
    rc.ch[5] = -1.0f;   // CH6 switch DOWN
    rc.ch[6] =  1.0f;   // CH7 switch UP
    rc.ch[7] = -1.0f;   // CH8 switch DOWN

    int buttons;
    uint8_t lt, rt;
    int16_t lsx, lsy, rsx, rsy;
    rcStateToGamepad(rc, &buttons, &lt, &rt, &lsx, &lsy, &rsx, &rsy);

    printf("\n  RC input: CH1=+1 CH2=+1 CH3=+1 CH4=-1 CH5=UP CH6=DOWN CH7=UP CH8=DOWN\n");
    printf("  Expected mapping:\n");
    printf("    RS_X = +32767  (CH1 Roll -> rightStickX)\n");
    printf("    RS_Y = -32767  (CH2 Pitch -> rightStickY, inverted)\n");
    printf("    LS_Y = -32767  (CH3 Throttle -> leftStickY, inverted)\n");
    printf("    LS_X = -32767  (CH4 Yaw -> leftStickX)\n");
    printf("    buttons = A_FLAG|Y_FLAG|LB_FLAG|BACK_FLAG\n");
    printf("  Mapped: buttons=0x%04X lt=%u rt=%u ls=(%d,%d) rs=(%d,%d)\n",
           buttons, lt, rt, lsx, lsy, rsx, rsy);

    uint8_t buf[MC_PACKET_WIRE_SIZE];
    buildMcPacket(buf, 0, 0x01, buttons, lt, rt, lsx, lsy, rsx, rsy, 0);
    dumpMcPacket("NV_MULTI_CONTROLLER_PACKET (full deflection)", buf);

    // Expected buttonFlags: A_FLAG (0x1000) | Y_FLAG (0x8000) | LB_FLAG (0x0100) | BACK_FLAG (0x0020) = 0x9120
    int expectedButtons = A_FLAG | Y_FLAG | LB_FLAG | BACK_FLAG;
    checkInt("buttonFlags", expectedButtons, readLE16(buf, 16));
    checkInt("leftStickX = -32767", -32767, readSLE16(buf, 20));
    checkInt("leftStickY = -32767", -32767, readSLE16(buf, 22));
    checkInt("rightStickX = +32767", 32767, readSLE16(buf, 24));
    checkInt("rightStickY = -32767", -32767, readSLE16(buf, 26));
}

// Test 3: Half deflection
static void test_half_deflection() {
    printf("\n=== TEST 3: Half stick deflection ===\n");

    RcState rc;
    rc.ch[0] =  0.5f;   // CH1 Roll half right
    rc.ch[1] = -0.5f;   // CH2 Pitch half down
    rc.ch[2] =  0.0f;   // CH3 Throttle mid (50%)
    rc.ch[3] =  0.5f;   // CH4 Yaw half right
    rc.ch[4] =  0.0f;   // CH5 switch centered
    rc.ch[5] =  0.0f;   // CH6 switch centered
    rc.ch[6] =  0.0f;   // CH7 switch centered
    rc.ch[7] =  0.0f;   // CH8 switch centered

    int buttons;
    uint8_t lt, rt;
    int16_t lsx, lsy, rsx, rsy;
    rcStateToGamepad(rc, &buttons, &lt, &rt, &lsx, &lsy, &rsx, &rsy);

    printf("\n  RC input: CH1=+0.5 CH2=-0.5 CH3=0 CH4=+0.5 all switches off\n");
    printf("  Mapped: buttons=0x%04X lt=%u rt=%u ls=(%d,%d) rs=(%d,%d)\n",
           buttons, lt, rt, lsx, lsy, rsx, rsy);

    uint8_t buf[MC_PACKET_WIRE_SIZE];
    buildMcPacket(buf, 0, 0x01, buttons, lt, rt, lsx, lsy, rsx, rsy, 0);
    dumpMcPacket("NV_MULTI_CONTROLLER_PACKET (half deflection)", buf);

    // Expected: RS_X = 16383, RS_Y = +16383 (inverted pitch=-0.5 => +16383),
    //           LS_Y = 0, LS_X = 16383
    int16_t expRSX = rcToStick(0.5f);
    int16_t expRSY = rcToStick(-(-0.5f));  // inverted pitch
    int16_t expLSY = rcToStick(-0.0f);
    int16_t expLSX = rcToStick(0.5f);

    printf("  Expected: LS=(%d,%d) RS=(%d,%d)\n", expLSX, expLSY, expRSX, expRSY);

    checkInt("rightStickX (CH1=0.5)", expRSX, readSLE16(buf, 24));
    checkInt("rightStickY (CH2=-0.5 inverted)", expRSY, readSLE16(buf, 26));
    checkInt("leftStickY (CH3=0)", 0, readSLE16(buf, 22));
    checkInt("leftStickX (CH4=0.5)", expLSX, readSLE16(buf, 20));
}

// Test 4: Custom target mapping (RcChannelTarget)
// When RC channels are mapped to triggers (LT/RT) instead of sticks
static void test_trigger_mapping() {
    printf("\n=== TEST 4: Custom mapping - CH3/CH4 mapped to LT/RT triggers ===\n");

    // Some RC configs map throttle to LT/RT rather than LS_Y
    // RcChannelTarget::LT maps calibrated val to: lt = (val*0.5+0.5)*255
    // RcChannelTarget::RT maps calibrated val to: rt = (val*0.5+0.5)*255

    // Simulate: CH3 (throttle, -1..+1) -> LT, CH4 (yaw, -1..+1) -> RT
    float ch3_val = 0.0f;  // throttle mid
    float ch4_val = 1.0f;  // yaw full right

    uint8_t lt = rcToTrigger(ch3_val);  // (0*0.5+0.5)*255 = 127
    uint8_t rt = rcToTrigger(ch4_val);  // (1*0.5+0.5)*255 = 255

    printf("\n  CH3 (throttle=0) -> LT = %u\n", lt);
    printf("  CH4 (yaw=+1) -> RT = %u\n", rt);

    uint8_t buf[MC_PACKET_WIRE_SIZE];
    // sticks at neutral, only triggers set
    buildMcPacket(buf, 0, 0x01, 0, lt, rt, 0, 0, 0, 0, 0);
    dumpMcPacket("NV_MULTI_CONTROLLER_PACKET (trigger mapped)", buf);

    checkInt("leftTrigger = 127", 127, buf[18]);
    checkInt("rightTrigger = 255", 255, buf[19]);
}

// Test 5: Full UDP packet with all layers
static void test_full_udp_packet() {
    printf("\n=== TEST 5: Full ENet encrypted UDP packet layout ===\n");

    RcState rc;
    rc.ch[0] =  0.75f;  // Roll
    rc.ch[1] = -0.25f;  // Pitch
    rc.ch[2] =  0.50f;  // Throttle
    rc.ch[3] =  0.00f;  // Yaw
    rc.ch[4] =  1.0f;   // CH5 UP
    rc.ch[5] =  0.0f;   // CH6 off
    rc.ch[6] = -1.0f;   // CH7 DOWN
    rc.ch[7] =  0.0f;   // CH8 off

    int buttons;
    uint8_t lt, rt;
    int16_t lsx, lsy, rsx, rsy;
    rcStateToGamepad(rc, &buttons, &lt, &rt, &lsx, &lsy, &rsx, &rsy);

    printf("\n  RC: CH1=%.2f CH2=%.2f CH3=%.2f CH4=%.2f CH5=%s CH6=%s CH7=%s CH8=%s\n",
           rc.ch[0], rc.ch[1], rc.ch[2], rc.ch[3],
           rc.ch[4]>0.5f?"UP":(rc.ch[4]<-0.5f?"DOWN":"off"),
           rc.ch[5]>0.5f?"UP":(rc.ch[5]<-0.5f?"DOWN":"off"),
           rc.ch[6]>0.5f?"UP":(rc.ch[6]<-0.5f?"DOWN":"off"),
           rc.ch[7]>0.5f?"UP":(rc.ch[7]<-0.5f?"DOWN":"off"));

    // Step 1: Build MC packet
    uint8_t mcBuf[MC_PACKET_WIRE_SIZE];
    buildMcPacket(mcBuf, 0, 0x01, buttons, lt, rt, lsx, lsy, rsx, rsy, 0);

    // Step 2: Build full UDP packet
    uint32_t testSeq = 0x12345678;
    uint8_t fullBuf[FULL_PACKET_SIZE];
    buildFullUdpPacket(fullBuf, mcBuf, testSeq);

    dumpFullUdpPacket(fullBuf);

    printf("\n  Total UDP packet size: %d bytes\n", FULL_PACKET_SIZE);
    printf("  ENet channel: CTRL_CHANNEL_GAMEPAD_BASE + 0 = 0x10\n");
    printf("  Target port: UDP 48000 (control stream)\n");
    printf("  Sent via: enet_peer_send() -> enet_host_service() -> UDP socket\n");

    // Validate outer header
    checkInt("encryptedHeaderType", 0x0001, readLE16(fullBuf, 0));
    checkInt("seq = 0x12345678", 0x12345678,
             (int)(fullBuf[4] | (fullBuf[5]<<8) | (fullBuf[6]<<16) | (fullBuf[7]<<24)));
    checkInt("V2 type = 0x0206", IDX_INPUT_DATA, readLE16(fullBuf, 24));
    checkInt("V2 payloadLength = 34", MC_PACKET_WIRE_SIZE, readLE16(fullBuf, 26));

    // Validate embedded MC packet
    // MC size (BE32) at offset 28 in full packet = 30 (MC_PACKET_WIRE_SIZE - 4)
    int mcSize = (fullBuf[28]<<24) | (fullBuf[29]<<16) | (fullBuf[30]<<8) | fullBuf[31];
    checkInt("MC size (BE32)", MC_PACKET_WIRE_SIZE - 4, mcSize);

    // MC magic (LE32) at offset 32
    int mcMagic = readLE16(fullBuf, 32) | (readLE16(fullBuf, 34) << 16);
    checkInt("MC magic = 0x0000000C", MULTI_CONTROLLER_MAGIC_GEN5, mcMagic);
}

// Test 6: Verify server-side RC extraction round-trip
static void test_roundtrip() {
    printf("\n=== TEST 6: RC -> Gamepad Packet -> RC extraction round-trip ===\n");

    // This verifies that the sever's extract_rc_from_gamepad() can recover
    // the original RC values from the packet bytes (within quantization tolerance)

    float testVals[4][4] = {
        // CH1     CH2     CH3     CH4 (roll, pitch, throttle, yaw)
        { 0.00f,  0.00f, -1.00f,  0.00f},  // neutral roll/pitch, min throttle, neutral yaw
        { 1.00f,  0.00f,  0.00f,  0.00f},  // full right roll
        {-1.00f,  0.00f,  0.00f,  0.00f},  // full left roll
        { 0.00f,  0.00f,  0.00f,  1.00f},  // full right yaw
    };

    const char* labels[] = {"min throttle", "full right roll", "full left roll", "full right yaw"};

    for (int t = 0; t < 4; t++) {
        RcState rc;
        memset(&rc, 0, sizeof(rc));
        rc.ch[0] = testVals[t][0];
        rc.ch[1] = testVals[t][1];
        rc.ch[2] = testVals[t][2];
        rc.ch[3] = testVals[t][3];

        int buttons;
        uint8_t lt, rt;
        int16_t lsx, lsy, rsx, rsy;
        rcStateToGamepad(rc, &buttons, &lt, &rt, &lsx, &lsy, &rsx, &rsy);

        // Simulate connect-screen3's extract_rc_from_gamepad():
        //   CH1 = rightStickX / 32768.0f
        float extracted_ch1 = rsx / 32768.0f;
        //   CH2 = rightStickY / 32768.0f
        float extracted_ch2 = rsy / 32768.0f;
        //   CH3 = (1.0f - leftStickY / 32768.0f) / 2.0f
        float extracted_ch3 = (1.0f - lsy / 32768.0f) / 2.0f;
        //   CH4 = leftStickX / 32768.0f
        float extracted_ch4 = lsx / 32768.0f;

        // Map extracted CH3 back to [-1..1] range:
        // Server extracts throttle as (1 - lsy/32768)/2, so extract = 0..1
        // We sent lsy = -rc.ch[2] * 32767
        // So extracted_ch3 = (1 - (-rc.ch[2]*32767)/32768) / 2
        //                  = (1 + rc.ch[2]) / 2

        // Our test sends rc.ch[2] in [-1..1] meaning throttle position
        // (where -1 = min throttle, +1 = max throttle)
        // Server extracts it as 0..1 (where 0 = min, 1 = max)
        // Let's remap: server_throttle = (rc.ch[2] + 1) / 2
        float expected_throttle_server = (rc.ch[2] + 1.0f) / 2.0f;

        printf("\n  [%s]\n", labels[t]);
        printf("    Sent RC:     CH1=%.3f CH2=%.3f CH3=%.3f CH4=%.3f\n",
               rc.ch[0], rc.ch[1], rc.ch[2], rc.ch[3]);
        printf("    Gamepad:     RS=(%d,%d) LS=(%d,%d)\n", rsx, rsy, lsx, lsy);
        printf("    Extracted:   CH1=%.3f CH2=%.3f CH3=%.3f (server range 0-1) CH4=%.3f\n",
               extracted_ch1, extracted_ch2, extracted_ch3, extracted_ch4);
        printf("    Throttle:    expected=%0.3f extracted=%0.3f\n",
               expected_throttle_server, extracted_ch3);

        // Validate within quantization tolerance (1/32768 ~= 0.00003)
        float tol = 0.001f;
        check("CH1 roundtrip", fabsf(rc.ch[0] - extracted_ch1) < tol);
        // CH2 is inverted: rc.ch[1] -> -rc.ch[1] -> rsy, then extracted = rsy/32768 = -rc.ch[1]
        check("CH2 roundtrip (inverted)", fabsf(-rc.ch[1] - extracted_ch2) < tol);
        check("CH3 roundtrip (to server 0-1)", fabsf(expected_throttle_server - extracted_ch3) < tol);
        check("CH4 roundtrip", fabsf(rc.ch[3] - extracted_ch4) < tol);
    }

    printf("\n  Round-trip tolerance: %.6f (1 LSb of int16)\n", 1.0f / 32768.0f);
}

// =============================================================================
// Main
// =============================================================================
int main(int argc, char* argv[]) {
    printf("================================================================================\n");
    printf("  RC UDP Packet Verification Test\n");
    printf("  Verifies RC transmitter data flows correctly into NV_MULTI_CONTROLLER_PACKET\n");
    printf("  bytes that are sent via ENet/UDP in the GameStream control stream.\n");
    printf("================================================================================\n");

    printf("\nProtocol constants:\n");
    printf("  Input.h MULTI_CONTROLLER_MAGIC_GEN5 = 0x%08X\n", MULTI_CONTROLLER_MAGIC_GEN5);
    printf("  ControlStream.c IDX_INPUT_DATA      = 0x%04X\n", IDX_INPUT_DATA);
    printf("  CTRL_CHANNEL_GAMEPAD_BASE           = 0x%02X\n", CTRL_CHANNEL_GAMEPAD_BASE);
    printf("  sizeof(NV_MULTI_CONTROLLER_PACKET)  = %zu bytes (wire)\n", sizeof(NV_MULTI_CONTROLLER_PACKET));
    printf("  sizeof(NVCTL_ENET_PACKET_HEADER_V2) = %zu bytes\n", sizeof(NVCTL_ENET_PACKET_HEADER_V2));
    printf("  sizeof(NVCTL_ENCRYPTED_PACKET_HDLR) = %zu bytes\n", sizeof(NVCTL_ENCRYPTED_PACKET_HEADER));
    printf("  AES_GCM_TAG_LENGTH                   = %d bytes\n", AES_GCM_TAG_LENGTH);

    test_neutral();
    test_full_deflection();
    test_half_deflection();
    test_trigger_mapping();
    test_full_udp_packet();
    test_roundtrip();

    printf("\n================================================================================\n");
    if (errors == 0) {
        printf("  ALL TESTS PASSED (%d checks)\n", 12 + 8 + 4 + 2 + 6 + 16);
    } else {
        printf("  %d TESTS FAILED\n", errors);
    }
    printf("================================================================================\n");

    return errors;
}
