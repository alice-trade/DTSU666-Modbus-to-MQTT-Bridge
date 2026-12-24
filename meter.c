#include <modbus/modbus.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <stdarg.h>
#include <errno.h>
#include <ctype.h>
#include "MQTTClient.h"

typedef struct {
    const char *name;
    const char *state_topic;
    const char *device_class;
    const char *value_template;
    const char *unit;
    const char *unique_id;
} SensorConfig;

SensorConfig sensors[] = {
    {"Phase Voltage Ua", "voltage/phase", "voltage", "{{ value_json.Ua }}", "V", "meter_ua"},
    {"Phase Voltage Ub", "voltage/phase", "voltage", "{{ value_json.Ub }}", "V", "meter_ub"},
    {"Phase Voltage Uc", "voltage/phase", "voltage", "{{ value_json.Uc }}", "V", "meter_uc"},
    {"Line Voltage Uab", "voltage/line", "voltage", "{{ value_json.Uab }}", "V", "meter_uab"},
    {"Line Voltage Ubc", "voltage/line", "voltage", "{{ value_json.Ubc }}", "V", "meter_ubc"},
    {"Line Voltage Uca", "voltage/line", "voltage", "{{ value_json.Uca }}", "V", "meter_uca"},
    {"Current phase A", "current", "current", "{{ value_json.Ia }}", "A", "meter_ia"},
    {"Current phase B", "current", "current", "{{ value_json.Ib }}", "A", "meter_ib"},
    {"Current phase C", "current", "current", "{{ value_json.Ic }}", "A", "meter_ic"},
    {"Active power total", "power/active", "power", "{{ value_json.Pt }}", "W", "meter_pt"},
    {"Active power phase A", "power/active", "power", "{{ value_json.Pa }}", "W", "meter_pa"},
    {"Active power phase B", "power/active", "power", "{{ value_json.Pb }}", "W", "meter_pb"},
    {"Active power phase C", "power/active", "power", "{{ value_json.Pc }}", "W", "meter_pc"},
    {"Reactive power total", "power/reactive", "power", "{{ value_json.Qt }}", "W", "meter_qt"},
    {"Reactive power phase A", "power/reactive", "power", "{{ value_json.Qa }}", "W", "meter_qa"},
    {"Reactive power phase B", "power/reactive", "power", "{{ value_json.Qb }}", "W", "meter_qb"},
    {"Reactive power phase C", "power/reactive", "power", "{{ value_json.Qc }}", "W", "meter_qc"},
    {"Power factor total", "power/factor", "power_factor", "{{ value_json.PFt }}", "", "meter_pft"},
    {"Power factor phase A", "power/factor", "power_factor", "{{ value_json.PFa }}", "", "meter_pfa"},
    {"Power factor phase B", "power/factor", "power_factor", "{{ value_json.PFb }}", "", "meter_pfb"},
    {"Power factor phase C", "power/factor", "power_factor", "{{ value_json.PFc }}", "", "meter_pfc"},
    {"Total power positive", "power/total", "energy", "{{ value_json.ImpEp }}", "kWh", "meter_impep"},
    {"Total power negative", "power/total", "energy", "{{ value_json.ExpEp }}", "kWh", "meter_expep"},
    {"Frequency", "quality", "frequency", "{{ value_json.Freq }}", "Hz", "meter_frequency"}
};

static volatile sig_atomic_t running = 1;
modbus_t *ctx = NULL;
MQTTClient client;
FILE *log_file = NULL;
char base_topic[64];
char discovery_topic[64];

static MQTTClient_connectOptions conn_opts = MQTTClient_connectOptions_initializer;
static MQTTClient_willOptions will_opts = MQTTClient_willOptions_initializer;


void send_ha_discovery(void);
int mqtt_reconnect(void);

void log_message(const char *level, const char *format, ...) {
    va_list args;
    va_start(args, format);
    char buf[1024];
    vsnprintf(buf, sizeof(buf), format, args);
    fprintf(stderr, "[%s] %s\n", level, buf);
    if (log_file) {
        fprintf(log_file, "[%s] %s\n", level, buf);
        fflush(log_file);
    }
    va_end(args);
}

static int raw_publish(const char *topic, const char *msg, int retained) {
    MQTTClient_message pubmsg = MQTTClient_message_initializer;
    pubmsg.payload = (void*)msg;
    pubmsg.payloadlen = (int)strlen(msg);
    pubmsg.qos = 1;
    pubmsg.retained = retained;
    MQTTClient_deliveryToken token;

    int rc = MQTTClient_publishMessage(client, topic, &pubmsg, &token);
    if (rc != MQTTCLIENT_SUCCESS) {
        log_message("ERROR", "Failed to publish to %s (code %d)", topic, rc);
    }
    return rc;
}


void send_message(const char *topic, const char *msg, int retained, int absolute) {
    if (!MQTTClient_isConnected(client)) {
        if (mqtt_reconnect() != 0) {
            return; // Пропускаем отправку до восстановления связи
        }
    }

    char full_topic[256];
    if (!absolute) snprintf(full_topic, sizeof(full_topic), "%s/%s", base_topic, topic);
    else snprintf(full_topic, sizeof(full_topic), "%s", topic);

    raw_publish(full_topic, msg, retained);
}

void send_ha_discovery() {
    for (size_t i = 0; i < sizeof(sensors)/sizeof(sensors[0]); i++) {
        char topic[256], payload[2048], full_state_topic[256];
        snprintf(full_state_topic, sizeof(full_state_topic), "%s/%s", base_topic, sensors[i].state_topic);
        snprintf(topic, sizeof(topic), "%s/sensor/%s_%s/config", discovery_topic, base_topic, sensors[i].unique_id);

	snprintf(payload, sizeof(payload),
	    "{\"name\": \"%s\", \"state_topic\": \"%s\", \"device_class\": \"%s\", \"value_template\": \"%s\", \"unit_of_measurement\": \"%s\", \"unique_id\": \"%s\", "
	    "\"device\": {\"name\": \"%s\", \"manufacturer\": \"Alice Trade Ltd\", \"model\": \"DTSU666\", \"identifiers\": [\"%s\"]}, "
	    "\"availability\": [{\"topic\": \"%s/state\", \"value_template\": \"{{ value_json.state }}\"}]}",
	    sensors[i].name, full_state_topic, sensors[i].device_class, sensors[i].value_template, sensors[i].unit, sensors[i].unique_id, 
	    base_topic, base_topic, base_topic);

        send_message(topic, payload, 1, 1);
    }
}

int mqtt_reconnect(void) {
    if (MQTTClient_isConnected(client)) {
        return 0;
    }
    log_message("WARNING", "MQTT connection lost. Attempting reconnect...");
    int rc = MQTTClient_connect(client, &conn_opts);
    if (rc == MQTTCLIENT_SUCCESS) {
        log_message("INFO", "MQTT reconnected successfully");
        send_ha_discovery();

	char state_topic[256];
        snprintf(state_topic, sizeof(state_topic), "%s/state", base_topic);
        raw_publish(state_topic, "{ \"state\": \"online\" }", 1);
        return 0;
    }
    log_message("ERROR", "MQTT reconnect failed with code %d", rc);
    return -1;
}


int at_modbus_connect(void) {
    const char *dsn = getenv("MODBUS_DSN");
    if (!dsn) dsn = getenv("MODBUS_HOST");
    if (!dsn) dsn = "192.168.0.4:502";

    // Пропускаем префиксы схемы, если указаны
    if (strncmp(dsn, "tcp://", 6) == 0) dsn += 6;
    else if (strncmp(dsn, "rtu://", 6) == 0) dsn += 6;

    if (strncmp(dsn, "/dev/", 5) == 0) {
        // --- РЕЖИМ MODBUS RTU (Serial) ---
        char device[64] = {0};
        int baud = 9600;
        int data_bit = 8;
        char parity = 'N';
        int stop_bit = 1;

        char dsn_copy[128];
        snprintf(dsn_copy, sizeof(dsn_copy), "%s", dsn);

        char *token = strtok(dsn_copy, ":");
        if (token) snprintf(device, sizeof(device), "%s", token);

        token = strtok(NULL, ":");
        if (token) baud = atoi(token);

        token = strtok(NULL, ":");
        if (token) {
            // Поддержка формата "8N1" или раздельного "8:N:1"
            if (strlen(token) >= 3 && isdigit(token[0]) && isalpha(token[1])) {
                data_bit = token[0] - '0';
                parity = (char)toupper(token[1]);
                stop_bit = token[2] - '0';
            } else {
                data_bit = atoi(token);
                token = strtok(NULL, ":");
                if (token) {
                    parity = (char)toupper(token[0]);
                    token = strtok(NULL, ":");
                    if (token) stop_bit = atoi(token);
                }
            }
        }

        log_message("INFO", "Connecting Modbus RTU: %s (%d baud, %d%c%d)", 
                    device, baud, data_bit, parity, stop_bit);

        ctx = modbus_new_rtu(device, baud, parity, data_bit, stop_bit);
        if (!ctx) {
            log_message("ERROR", "Failed to create RTU context for %s", device);
            return -1;
        }

        // Для RS485 адаптеров полезно включить RTS (при необходимости)
        // modbus_rtu_set_serial_mode(ctx, MODBUS_RTU_RS485);

    } else {
        // --- РЕЖИМ MODBUS TCP ---
        char ip[64] = {0};
        int port = 502;
        const char *colon = strchr(dsn, ':');
        if (colon) {
            size_t ip_len = colon - dsn;
            if (ip_len >= sizeof(ip)) ip_len = sizeof(ip) - 1;
            strncpy(ip, dsn, ip_len);
            ip[ip_len] = '\0';
            port = atoi(colon + 1);
        } else {
            strncpy(ip, dsn, sizeof(ip) - 1);
            ip[sizeof(ip) - 1] = '\0';
        }

        log_message("INFO", "Connecting Modbus TCP: %s:%d", ip, port);
        ctx = modbus_new_tcp(ip, port);
        if (!ctx) {
            log_message("ERROR", "Failed to create TCP context for %s:%d", ip, port);
            return -1;
        }
        modbus_set_indication_timeout(ctx, 1, 0);
    }

    // Таймаут ответа: 2 секунды
    modbus_set_response_timeout(ctx, 2, 0);
    modbus_set_byte_timeout(ctx, 0, 500000);

    const char *slave_id_str = getenv("MODBUS_SLAVE_ID");
    modbus_set_slave(ctx, slave_id_str ? atoi(slave_id_str) : 2);

    if (modbus_connect(ctx) == -1) {
        log_message("ERROR", "Modbus connect failed: %s", modbus_strerror(errno));
        modbus_free(ctx);
        ctx = NULL;
        return -1;
    }

    log_message("INFO", "Modbus connected successfully");
    return 0;
}

void read_meter_data() {
    char buf[512];
    if (!ctx && at_modbus_connect() == -1) return;
    uint16_t tab_reg[64];
// 1
    if (modbus_read_input_registers(ctx, 0x06, 2, tab_reg) == -1) {
        modbus_close(ctx); modbus_free(ctx); ctx = NULL; return;
    }

    int irat  = tab_reg[0];
    int urat  = tab_reg[1];

    snprintf(buf, sizeof(buf), "{ \"UrAt\": %d, \"IrAt\": %d }", urat, irat);
    send_message("parameters", buf, 1, 0);

// 2
    if (modbus_read_input_registers(ctx, 0x2000, 34, tab_reg) == -1) {
        modbus_close(ctx); modbus_free(ctx); ctx = NULL; return;
    }
    snprintf(buf, sizeof(buf), "{ \"Ua\": %.0f, \"Ub\": %.0f, \"Uc\": %.0f }", 
             modbus_get_float_abcd(&tab_reg[6])*urat*0.1*0.1, modbus_get_float_abcd(&tab_reg[8])*urat*0.1*0.1, modbus_get_float_abcd(&tab_reg[10])*urat*0.1*0.1);
    send_message("voltage/phase", buf, 1, 0);

    snprintf(buf, sizeof(buf), "{ \"Uab\": %.0f, \"Ubc\": %.0f, \"Uca\": %.0f }", 
	    modbus_get_float_abcd(&tab_reg[0])*urat*0.1*0.1, modbus_get_float_abcd(&tab_reg[2])*urat*0.1*0.1, modbus_get_float_abcd(&tab_reg[4])*urat*0.1*0.1);
    send_message("voltage/line", buf, 1, 0);

    snprintf(buf, sizeof(buf), "{ \"Ia\": %.1f, \"Ib\": %.1f, \"Ic\": %.1f }", 
	    modbus_get_float_abcd(&tab_reg[12])*irat*0.001, modbus_get_float_abcd(&tab_reg[14])*irat*0.001, modbus_get_float_abcd(&tab_reg[16])*irat*0.001);
    send_message("current", buf, 1, 0);

    snprintf(buf, sizeof(buf), "{ \"Pt\": %.0f, \"Pa\": %.0f, \"Pb\": %.0f, \"Pc\": %.0f }", 
	    modbus_get_float_abcd(&tab_reg[18])*urat*0.1*irat*0.1, modbus_get_float_abcd(&tab_reg[20])*urat*0.1*irat*0.1, modbus_get_float_abcd(&tab_reg[22])*urat*0.1*irat*0.1, modbus_get_float_abcd(&tab_reg[24])*urat*0.1*irat*0.1);
    send_message("power/active", buf, 1, 0);

    snprintf(buf, sizeof(buf), "{ \"Qt\": %.0f, \"Qa\": %.0f, \"Qb\":%.0f, \"Qc\":%.0f }", 
	    modbus_get_float_abcd(&tab_reg[26])*urat*0.1*irat*0.1, modbus_get_float_abcd(&tab_reg[28])*urat*0.1*irat*0.1, modbus_get_float_abcd(&tab_reg[30])*urat*0.1*irat*0.1, modbus_get_float_abcd(&tab_reg[32])*urat*0.1*irat*0.1);
    send_message("power/reactive", buf, 1, 0);

    if (modbus_read_input_registers(ctx, 0x2044, 4, tab_reg) == -1) {
        modbus_close(ctx); modbus_free(ctx); ctx = NULL; return;
    }

    snprintf(buf, sizeof(buf), "{ \"Freq\": %.0f, \"DmPt\": %.1f }", 
	    modbus_get_float_abcd(&tab_reg[0])*0.01, modbus_get_float_abcd(&tab_reg[2]));
    send_message("quality", buf, 1, 0);

    if (modbus_read_input_registers(ctx, 0x202a, 8, tab_reg) == -1) {
        modbus_close(ctx); modbus_free(ctx); ctx = NULL; return;
    }

    snprintf(buf, sizeof(buf), "{ \"PFt\": %.2f, \"PFa\": %.2f, \"PFb\": %.2f, \"PFc\": %.2f }", 
	    modbus_get_float_abcd(&tab_reg[0])*0.001, modbus_get_float_abcd(&tab_reg[2])*0.001, modbus_get_float_abcd(&tab_reg[4])*0.001, modbus_get_float_abcd(&tab_reg[6])*0.001);
    send_message("power/factor", buf, 1, 0);

    if (modbus_read_input_registers(ctx, 0x401e, 12, tab_reg) == -1) {
        modbus_close(ctx); modbus_free(ctx); ctx = NULL; return;
    }

    snprintf(buf, sizeof(buf), "{ \"ImpEp\": %.0f, \"ExpEp\": %.0f }", 
	    modbus_get_float_abcd(&tab_reg[0])*urat*irat*0.1, modbus_get_float_abcd(&tab_reg[10])*urat*irat*0.1);
    send_message("power/total", buf, 1, 0);
}

void signal_handler(int sig) { 
    (void)sig;
    running = 0; 
}

int main() {
    char will_topic[256];

    log_file = fopen("./meter.log", "a");
    signal(SIGTERM, signal_handler); signal(SIGINT, signal_handler);

    const char *interval_env = getenv("POLL_INTERVAL");
    int poll_interval = interval_env ? atoi(interval_env) : 5;
    if (poll_interval <= 0) poll_interval = 5;

    snprintf(base_topic, sizeof(base_topic), "%s", getenv("BASE_TOPIC") ? getenv("BASE_TOPIC") : "meter");
    snprintf(discovery_topic, sizeof(discovery_topic), "%s", getenv("DISCOVERY_TOPIC") ? getenv("DISCOVERY_TOPIC") : "homeassistant");

    const char *host = getenv("MQTT_HOST") ? getenv("MQTT_HOST") : "tcp://127.0.0.1:1883";
    if (MQTTClient_create(&client, host, base_topic, MQTTCLIENT_PERSISTENCE_NONE, NULL) != MQTTCLIENT_SUCCESS) {
	log_message("ERROR", "Error MQTT create");
	return 1;
    }

    snprintf(will_topic, sizeof(will_topic), "%s/state", base_topic);
    will_opts.topicName = will_topic;
    will_opts.message = "{ \"state\": \"offline\" }";
    will_opts.retained = 1;
    conn_opts.will = &will_opts;
    conn_opts.username = getenv("MQTT_USER");
    conn_opts.password = getenv("MQTT_PASS");
    conn_opts.keepAliveInterval = 20;
    conn_opts.cleansession = 1;

    if (MQTTClient_connect(client, &conn_opts) != MQTTCLIENT_SUCCESS) {
	log_message("ERROR", "Error MQTT connect");
	return 1;
    }

    send_ha_discovery();

    send_message("state", "{ \"state\": \"online\" }", 1, 0);

    while (running) {
        read_meter_data();
        for (int i = 0; i < poll_interval * 10 && running; i++) {
            usleep(100000);
        }
    }

    send_message("state", "{ \"state\": \"offline\" }", 1, 0);
    MQTTClient_disconnect(client, 10000);
    MQTTClient_destroy(&client);
    if (ctx!=NULL) {
	modbus_close(ctx); 
	modbus_free(ctx);
    }
    if (log_file) fclose(log_file);
    return 0;
}
