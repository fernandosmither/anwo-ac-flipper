#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <gui/view_port.h>
#include <gui/elements.h>
#include <input/input.h>
#include <infrared_transmit.h>
#include <notification/notification.h>
#include <notification/notification_messages.h>

#define TAG "AnwoAC"

/* --- Gree IR Protocol --- */

#define GREE_HDR_MARK  9080
#define GREE_HDR_SPACE 4450
#define GREE_BIT_MARK  620
#define GREE_ONE_SPACE 1600
#define GREE_ZERO_SPACE 540
#define GREE_MSG_GAP   19950
#define GREE_TIMINGS   139  /* total timing values per signal */

/* Mode values for byte0 (includes power ON + fan auto) */
typedef enum {
    AcModeCool = 0,
    AcModeHeat,
    AcModeDry,
    AcModeFan,
    AcModeAuto,
    AcModeCount,
} AcMode;

/* Fan speed */
typedef enum {
    AcFanAuto = 0,
    AcFanLow,
    AcFanMed,
    AcFanHigh,
    AcFanCount,
} AcFan;

static const char* mode_names[] = {"Cool", "Heat", "Dry", "Fan", "Auto"};
static const char* fan_names[] = {"Auto", "Low", "Med", "High"};

/* Gree byte0: bits[2:0]=mode, bit[3]=power, bits[5:4]=fan */
static const uint8_t gree_mode_bits[] = {
    0x01, /* Cool */
    0x04, /* Heat */
    0x02, /* Dry */
    0x03, /* Fan */
    0x00, /* Auto */
};

static const uint8_t gree_fan_bits[] = {
    0x00, /* Auto */
    0x01, /* Low */
    0x02, /* Med */
    0x03, /* High */
};

/* App state */
typedef struct {
    AcMode mode;
    AcFan fan;
    int temp;       /* 16-30 */
    bool power;     /* true = ON */
    bool sending;   /* true while transmitting */
} AcState;

static uint8_t gree_build_byte0(const AcState* s) {
    uint8_t b = gree_mode_bits[s->mode];
    if(s->power) b |= (1 << 3);
    b |= (gree_fan_bits[s->fan] << 4);
    return b;
}

static uint8_t gree_checksum(uint8_t b0, uint8_t b1) {
    return (((b0 & 0x0F) + (b1 & 0x0F) + 10) & 0x0F) << 4;
}

static void gree_encode_byte_lsb(uint32_t* timings, size_t* idx, uint8_t byte_val) {
    for(int i = 0; i < 8; i++) {
        timings[(*idx)++] = GREE_BIT_MARK;
        timings[(*idx)++] = ((byte_val >> i) & 1) ? GREE_ONE_SPACE : GREE_ZERO_SPACE;
    }
}

static void gree_build_signal(const AcState* state, uint32_t* timings) {
    uint8_t b0, b1, b2, b3, b4, b5, b6, b7;

    if(!state->power) {
        /* Power OFF: use known working Off state */
        b0 = 0x40; b1 = 0x09; b2 = 0x20; b3 = 0x50;
        b4 = 0x00; b5 = 0x00; b6 = 0x00;
        b7 = gree_checksum(b0, b1);
    } else {
        b0 = gree_build_byte0(state);
        b1 = (state->temp - 16) & 0x0F;
        b2 = 0x60;
        b3 = 0x50;
        b4 = 0x00; b5 = 0x00; b6 = 0x00;
        b7 = gree_checksum(b0, b1);
    }

    /* Check bits (constant for this model) */
    uint8_t check_bits[3] = {0, 1, 0};

    size_t idx = 0;

    /* Header */
    timings[idx++] = GREE_HDR_MARK;
    timings[idx++] = GREE_HDR_SPACE;

    /* First 4 bytes (LSB first) */
    uint8_t first_half[4] = {b0, b1, b2, b3};
    for(int b = 0; b < 4; b++) {
        gree_encode_byte_lsb(timings, &idx, first_half[b]);
    }

    /* 3 check bits */
    for(int i = 0; i < 3; i++) {
        timings[idx++] = GREE_BIT_MARK;
        timings[idx++] = check_bits[i] ? GREE_ONE_SPACE : GREE_ZERO_SPACE;
    }

    /* Connector mark + message gap */
    timings[idx++] = GREE_BIT_MARK;
    timings[idx++] = GREE_MSG_GAP;

    /* Second 4 bytes (LSB first) */
    uint8_t second_half[4] = {b4, b5, b6, b7};
    for(int b = 0; b < 4; b++) {
        gree_encode_byte_lsb(timings, &idx, second_half[b]);
    }

    /* Footer mark */
    timings[idx++] = GREE_BIT_MARK;

    /* idx should be GREE_TIMINGS (139) */
    furi_assert(idx == GREE_TIMINGS);
}

/* --- UI --- */

static void draw_callback(Canvas* canvas, void* context) {
    AcState* state = (AcState*)context;

    canvas_clear(canvas);

    /* Title */
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str_aligned(canvas, 64, 2, AlignCenter, AlignTop, "ANWO AC Remote");

    /* Divider */
    canvas_draw_line(canvas, 0, 14, 128, 14);

    /* Mode */
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 4, 26, "Mode:");
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 40, 26, mode_names[state->mode]);

    /* Temperature */
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 4, 38, "Temp:");
    canvas_set_font(canvas, FontPrimary);
    char temp_str[8];
    snprintf(temp_str, sizeof(temp_str), "%d C", state->temp);
    canvas_draw_str(canvas, 40, 38, temp_str);

    /* Fan */
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 4, 50, "Fan:");
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 40, 50, fan_names[state->fan]);

    /* Power indicator */
    canvas_set_font(canvas, FontSecondary);
    if(state->power) {
        canvas_draw_str(canvas, 90, 26, "[ON]");
    } else {
        canvas_draw_str(canvas, 90, 26, "[OFF]");
    }

    /* Sending indicator */
    if(state->sending) {
        canvas_set_font(canvas, FontPrimary);
        canvas_draw_str_aligned(canvas, 100, 44, AlignCenter, AlignCenter, ">> IR");
    }

    /* Bottom buttons */
    canvas_set_font(canvas, FontSecondary);
    elements_button_left(canvas, "Mode");
    elements_button_right(canvas, "Fan");
    elements_button_center(canvas, "Send");
}

static void input_callback(InputEvent* event, void* context) {
    FuriMessageQueue* queue = (FuriMessageQueue*)context;
    furi_message_queue_put(queue, event, FuriWaitForever);
}

/* --- Main --- */

int32_t anwo_ac_app(void* p) {
    UNUSED(p);

    /* State */
    AcState state = {
        .mode = AcModeCool,
        .fan = AcFanAuto,
        .temp = 24,
        .power = true,
        .sending = false,
    };

    /* Message queue */
    FuriMessageQueue* event_queue = furi_message_queue_alloc(8, sizeof(InputEvent));

    /* ViewPort */
    ViewPort* view_port = view_port_alloc();
    view_port_draw_callback_set(view_port, draw_callback, &state);
    view_port_input_callback_set(view_port, input_callback, event_queue);

    /* GUI */
    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, view_port, GuiLayerFullscreen);

    /* Notifications */
    NotificationApp* notifications = furi_record_open(RECORD_NOTIFICATION);

    /* IR timings buffer */
    uint32_t ir_timings[GREE_TIMINGS];

    /* Main loop */
    bool running = true;
    InputEvent event;

    while(running) {
        if(furi_message_queue_get(event_queue, &event, 100) == FuriStatusOk) {
            if(event.type == InputTypeShort || event.type == InputTypeRepeat) {
                switch(event.key) {
                case InputKeyUp:
                    if(state.temp < 30) state.temp++;
                    break;
                case InputKeyDown:
                    if(state.temp > 16) state.temp--;
                    break;
                case InputKeyLeft:
                    /* Cycle mode */
                    state.mode = (state.mode + 1) % AcModeCount;
                    break;
                case InputKeyRight:
                    /* Cycle fan speed */
                    state.fan = (state.fan + 1) % AcFanCount;
                    break;
                case InputKeyOk:
                    if(event.type == InputTypeShort) {
                        /* Send IR signal */
                        state.sending = true;
                        view_port_update(view_port);

                        gree_build_signal(&state, ir_timings);
                        infrared_send_raw_ext(
                            ir_timings, GREE_TIMINGS, true, 38000, 0.33f);

                        notification_message(notifications, &sequence_success);
                        state.sending = false;
                    }
                    break;
                case InputKeyBack:
                    running = false;
                    break;
                default:
                    break;
                }

                /* Long press OK = toggle power */
                if(event.key == InputKeyOk && event.type == InputTypeRepeat) {
                    /* Already handled above */
                }
            }

            /* Long press OK toggles power on/off */
            if(event.key == InputKeyOk && event.type == InputTypeLong) {
                state.power = !state.power;
                state.sending = true;
                view_port_update(view_port);

                gree_build_signal(&state, ir_timings);
                infrared_send_raw_ext(
                    ir_timings, GREE_TIMINGS, true, 38000, 0.33f);

                notification_message(notifications, &sequence_success);
                state.sending = false;
            }

            view_port_update(view_port);
        }
    }

    /* Cleanup */
    gui_remove_view_port(gui, view_port);
    view_port_free(view_port);
    furi_message_queue_free(event_queue);
    furi_record_close(RECORD_GUI);
    furi_record_close(RECORD_NOTIFICATION);

    return 0;
}
