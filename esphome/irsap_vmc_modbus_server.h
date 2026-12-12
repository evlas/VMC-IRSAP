#pragma once

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <lwip/sockets.h>
#include <map>
#include <unistd.h>

#include "esphome/components/network/util.h"

class IrsapVmcModbusServer {
 public:
  static constexpr uint16_t kDefaultPort = 502;
  static constexpr uint8_t kMaxClients = 4;

  // Register addresses (Dixell iPro.GENIUS / IRSAP HRD VMC)
  static constexpr uint16_t REG_TEMP_RIPRESA = 0x2000;
  static constexpr uint16_t REG_TEMP_IMMISSIONE = 0x2001;
  static constexpr uint16_t REG_QUALITA_ARIA = 0x2002;
  static constexpr uint16_t REG_TEMP_ESPULSIONE = 0x2003;
  static constexpr uint16_t REG_UMIDITA_RIPRESA = 0x2006;

  static constexpr uint16_t REG_ALLARME_GENERALE = 0x2013;
  static constexpr uint16_t REG_DIFF_REGOLAZIONE = 0x2023;
  static constexpr uint16_t REG_DIFF_UMIDITA = 0x2024;
  static constexpr uint16_t REG_ESTATE_INVERNO = 0x2027;
  static constexpr uint16_t REG_ON_OFF = 0x2035;

  static constexpr uint16_t REG_VEL_ESPULSIONE = 0x2043;
  static constexpr uint16_t REG_VEL_RINNOVO = 0x2045;
  static constexpr uint16_t REG_VEL_RINNOVO_DEU = 0x2046;
  static constexpr uint16_t REG_SET_REG_ESTIVO = 0x2048;
  static constexpr uint16_t REG_SET_UMIDITA_ESTIVO = 0x2049;
  static constexpr uint16_t REG_SET_REG_INVERNALE = 0x2054;
  static constexpr uint16_t REG_SET_UMIDITA_INV = 0x2055;

  static constexpr uint16_t REG_RTC_GIORNO = 0x4000;
  static constexpr uint16_t REG_RTC_MESE = 0x4001;
  static constexpr uint16_t REG_RTC_ANNO = 0x4002;
  static constexpr uint16_t REG_RTC_ORA = 0x4003;
  static constexpr uint16_t REG_RTC_MINUTI = 0x4004;
  static constexpr uint16_t REG_RTC_DAYWEEK = 0x4005;

  static constexpr uint16_t REG_TEMP_ARIA_ESTERNA = 0x4500;

  static constexpr uint16_t REG_TIPOLOGIA_FASCIA_1 = 0x3654;
  static constexpr uint16_t REG_TIPOLOGIA_FASCIA_3 = 0x3655;
  static constexpr uint16_t REG_TIPOLOGIA_FASCIA_2 = 0x3658;

  static constexpr uint16_t REG_FASCIA_ORA_START_1 = 0xAAA0;
  static constexpr uint16_t REG_ON_OFF_FASCE = 0xAAA6;

  static constexpr uint16_t REG_AI_BASE = 0xF000;
  static constexpr uint16_t REG_AO_BASE = 0xF020;
  static constexpr uint16_t REG_DI_BASE = 0xF050;
  static constexpr uint16_t REG_RL_BASE = 0xF080;

  explicit IrsapVmcModbusServer(uint16_t port = kDefaultPort, uint8_t slave_id = 1)
      : port_(port), slave_id_(slave_id) {
    for (uint8_t i = 0; i < kMaxClients; ++i) {
      clients_[i].fd = -1;
      clients_[i].rx_len = 0;
    }
    init_default_registers();
  }

  void init_default_registers() {
    regs_.clear();

    // 1. Sonde (0x2000..0x2006)
    for (uint16_t a = 0x2000; a <= 0x2006; ++a) regs_[a] = 0;
    regs_[REG_TEMP_RIPRESA] = static_cast<uint16_t>(int16_t(215));     // 21.5 C
    regs_[REG_TEMP_IMMISSIONE] = static_cast<uint16_t>(int16_t(198));  // 19.8 C
    regs_[REG_QUALITA_ARIA] = 450;                                     // 450 ppm / AQI
    regs_[REG_TEMP_ESPULSIONE] = static_cast<uint16_t>(int16_t(145));  // 14.5 C
    regs_[REG_UMIDITA_RIPRESA] = 52;                                   // 52 %

    // 2. Allarmi & Stato (0x2013, 0x2023..0x2027, 0x2035)
    regs_[REG_ALLARME_GENERALE] = 0;
    for (uint16_t a = 0x2023; a <= 0x2027; ++a) regs_[a] = 0;
    regs_[REG_DIFF_REGOLAZIONE] = 10;   // 1.0 C
    regs_[REG_DIFF_UMIDITA] = 5;        // 5 %
    regs_[REG_ESTATE_INVERNO] = 0;      // 0 = Inverno, 1 = Estate
    regs_[REG_ON_OFF] = 1;              // 1 = Accesa

    // 3. Ventilazione e Setpoint (0x2043..0x2055)
    for (uint16_t a = 0x2043; a <= 0x2055; ++a) regs_[a] = 0;
    regs_[REG_VEL_ESPULSIONE] = 2;
    regs_[REG_VEL_RINNOVO] = 2;
    regs_[REG_VEL_RINNOVO_DEU] = 2;
    regs_[REG_SET_REG_ESTIVO] = static_cast<uint16_t>(int16_t(250));     // 25.0 C
    regs_[REG_SET_UMIDITA_ESTIVO] = 55;
    regs_[REG_SET_REG_INVERNALE] = static_cast<uint16_t>(int16_t(210));  // 21.0 C
    regs_[REG_SET_UMIDITA_INV] = 50;

    // 4. Orologio RTC (0x4000..0x4005)
    regs_[REG_RTC_GIORNO] = 1;
    regs_[REG_RTC_MESE] = 1;
    regs_[REG_RTC_ANNO] = 2026;
    regs_[REG_RTC_ORA] = 12;
    regs_[REG_RTC_MINUTI] = 0;
    regs_[REG_RTC_DAYWEEK] = 1;

    // 5. Aria Esterna (0x4500)
    regs_[REG_TEMP_ARIA_ESTERNA] = static_cast<uint16_t>(int16_t(110));  // 11.0 C

    // 6. Tipologia fasce (0x3654, 0x3655, 0x3658)
    regs_[REG_TIPOLOGIA_FASCIA_1] = 1;
    regs_[REG_TIPOLOGIA_FASCIA_3] = 1;
    regs_[REG_TIPOLOGIA_FASCIA_2] = 1;

    // 7. Fasce Orarie (0xAAA0..0xAAAD)
    regs_[0xAAA0] = 7;   // Start 1: 07:00
    regs_[0xAAA1] = 13;  // Start 2: 13:00
    regs_[0xAAA2] = 19;  // Start 3: 19:00
    regs_[0xAAA3] = 9;   // Stop 1: 09:00
    regs_[0xAAA4] = 15;  // Stop 2: 15:00
    regs_[0xAAA5] = 23;  // Stop 3: 23:00
    regs_[REG_ON_OFF_FASCE] = 0;
    for (uint16_t a = 0xAAA7; a <= 0xAAAD; ++a) regs_[a] = 1;

    // 8. I/O Fisici (AI, AO, DI, RL)
    for (uint16_t i = 0; i < 6; ++i) regs_[REG_AI_BASE + i] = 0;
    for (uint16_t i = 0; i < 4; ++i) regs_[REG_AO_BASE + i] = 0;
    for (uint16_t i = 0; i < 8; ++i) regs_[REG_DI_BASE + i] = 0;
    for (uint16_t i = 0; i < 8; ++i) regs_[REG_RL_BASE + i] = 0;

    update_actuators_from_state();
  }

  void loop() {
    if (!esphome::network::is_connected()) {
      return;
    }

    if (listen_fd_ < 0) {
      start_listener();
      if (listen_fd_ < 0) return;
    }

    // Accept pending clients (non-blocking)
    while (true) {
      struct sockaddr_in addr {};
      socklen_t addr_len = sizeof(addr);
      int cfd = lwip_accept(listen_fd_, reinterpret_cast<struct sockaddr *>(&addr), &addr_len);
      if (cfd < 0) break;

      set_nonblocking(cfd);
      int one = 1;
      lwip_setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));

      bool placed = false;
      for (uint8_t i = 0; i < kMaxClients; ++i) {
        if (clients_[i].fd < 0) {
          clients_[i].fd = cfd;
          clients_[i].rx_len = 0;
          placed = true;
          break;
        }
      }
      if (!placed) {
        close_client(clients_[0]);
        clients_[0].fd = cfd;
        clients_[0].rx_len = 0;
      }
    }

    // Service active clients
    for (uint8_t i = 0; i < kMaxClients; ++i) {
      if (clients_[i].fd >= 0) {
        service_client(clients_[i]);
      }
    }
  }

  void update_rtc(int day, int month, int year, int hour, int minute, int day_of_week) {
    regs_[REG_RTC_GIORNO] = static_cast<uint16_t>(day);
    regs_[REG_RTC_MESE] = static_cast<uint16_t>(month);
    regs_[REG_RTC_ANNO] = static_cast<uint16_t>(year);
    regs_[REG_RTC_ORA] = static_cast<uint16_t>(hour);
    regs_[REG_RTC_MINUTI] = static_cast<uint16_t>(minute);
    regs_[REG_RTC_DAYWEEK] = static_cast<uint16_t>(day_of_week);
  }

  void simulate_physics(bool auto_physics) {
    update_actuators_from_state();
    if (!auto_physics) return;

    float t_rip = get_signed(REG_TEMP_RIPRESA) / 10.0f;
    float t_est = get_signed(REG_TEMP_ARIA_ESTERNA) / 10.0f;
    bool is_on = regs_[REG_ON_OFF] != 0;
    uint16_t vel_rinn = regs_[REG_VEL_RINNOVO];
    if (vel_rinn < 1) vel_rinn = 1;
    if (vel_rinn > 3) vel_rinn = 3;

    float eff = 0.87f - (0.03f * vel_rinn);
    float target_imm = is_on ? (t_est + eff * (t_rip - t_est)) : t_rip;
    float target_esp = is_on ? (t_rip - eff * (t_rip - t_est)) : t_rip;

    float cur_imm = get_signed(REG_TEMP_IMMISSIONE) / 10.0f;
    float cur_esp = get_signed(REG_TEMP_ESPULSIONE) / 10.0f;

    float next_imm = cur_imm + (target_imm - cur_imm) * 0.25f;
    float next_esp = cur_esp + (target_esp - cur_esp) * 0.25f;

    set_signed(REG_TEMP_IMMISSIONE, static_cast<int16_t>(std::lround(next_imm * 10.0f)));
    set_signed(REG_TEMP_ESPULSIONE, static_cast<int16_t>(std::lround(next_esp * 10.0f)));

    regs_[REG_AI_BASE + 0] = regs_[REG_TEMP_RIPRESA];
    regs_[REG_AI_BASE + 1] = regs_[REG_TEMP_IMMISSIONE];
    regs_[REG_AI_BASE + 2] = regs_[REG_TEMP_ESPULSIONE];
    regs_[REG_AI_BASE + 3] = regs_[REG_TEMP_ARIA_ESTERNA];
    regs_[REG_AI_BASE + 4] = regs_[REG_UMIDITA_RIPRESA];
    regs_[REG_AI_BASE + 5] = regs_[REG_QUALITA_ARIA];
  }

  uint16_t get_reg(uint16_t addr) const {
    auto it = regs_.find(addr);
    return it != regs_.end() ? it->second : 0;
  }

  void set_reg(uint16_t addr, uint16_t val) {
    regs_[addr] = val;
    update_actuators_from_state();
  }

  int16_t get_signed(uint16_t addr) const {
    return static_cast<int16_t>(get_reg(addr));
  }

  void set_signed(uint16_t addr, int16_t val) {
    regs_[addr] = static_cast<uint16_t>(val);
  }

  uint32_t request_count() const { return request_count_; }

  uint8_t connected_clients() const {
    uint8_t count = 0;
    for (uint8_t i = 0; i < kMaxClients; ++i) {
      if (clients_[i].fd >= 0) ++count;
    }
    return count;
  }

 private:
  struct ClientSlot {
    int fd;
    uint8_t rx_buf[264];
    size_t rx_len;
  };

  static void set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
      fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
  }

  void start_listener() {
    int fd = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (fd < 0) return;

    int opt = 1;
    lwip_setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    set_nonblocking(fd);

    struct sockaddr_in addr {};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port_);

    if (lwip_bind(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) != 0 ||
        lwip_listen(fd, kMaxClients) != 0) {
      lwip_close(fd);
      return;
    }
    listen_fd_ = fd;
  }

  static void close_client(ClientSlot &slot) {
    if (slot.fd >= 0) {
      lwip_close(slot.fd);
      slot.fd = -1;
    }
    slot.rx_len = 0;
  }

  void service_client(ClientSlot &slot) {
    while (slot.rx_len < sizeof(slot.rx_buf)) {
      ssize_t n = lwip_recv(slot.fd, slot.rx_buf + slot.rx_len,
                            sizeof(slot.rx_buf) - slot.rx_len, 0);
      if (n > 0) {
        slot.rx_len += static_cast<size_t>(n);
      } else if (n == 0) {
        close_client(slot);
        return;
      } else {
        if (errno == EWOULDBLOCK || errno == EAGAIN) break;
        close_client(slot);
        return;
      }
    }

    while (slot.rx_len >= 7) {
      uint16_t tx_id = (static_cast<uint16_t>(slot.rx_buf[0]) << 8) | slot.rx_buf[1];
      uint16_t proto_id = (static_cast<uint16_t>(slot.rx_buf[2]) << 8) | slot.rx_buf[3];
      uint16_t mbap_len = (static_cast<uint16_t>(slot.rx_buf[4]) << 8) | slot.rx_buf[5];
      uint8_t unit_id = slot.rx_buf[6];

      if (proto_id != 0 || mbap_len < 2 || mbap_len > 256) {
        close_client(slot);
        return;
      }

      size_t total_len = 6 + static_cast<size_t>(mbap_len);
      if (slot.rx_len < total_len) {
        break;  // Wait for remaining bytes
      }

      const uint8_t *pdu = slot.rx_buf + 7;
      uint16_t pdu_len = mbap_len - 1;

      if (unit_id == slave_id_ || unit_id == 0) {
        ++request_count_;
        uint8_t func = pdu[0];
        switch (func) {
          case 0x03:
          case 0x04:
            handle_read_registers(slot.fd, tx_id, unit_id, func, pdu, pdu_len);
            break;
          case 0x06:
            handle_write_single(slot.fd, tx_id, unit_id, func, pdu, pdu_len);
            break;
          case 0x10:
            handle_write_multiple(slot.fd, tx_id, unit_id, func, pdu, pdu_len);
            break;
          default:
            send_exception(slot.fd, tx_id, unit_id, func, 0x01);
            break;
        }
      }

      size_t rem = slot.rx_len - total_len;
      if (rem > 0) {
        std::memmove(slot.rx_buf, slot.rx_buf + total_len, rem);
      }
      slot.rx_len = rem;
    }
  }

  void update_actuators_from_state() {
    bool is_on = regs_[REG_ON_OFF] != 0;
    bool is_summer = regs_[REG_ESTATE_INVERNO] != 0;
    bool has_alarm = regs_[REG_ALLARME_GENERALE] != 0;

    uint16_t v_esp = regs_[REG_VEL_ESPULSIONE];
    uint16_t v_rinn = regs_[REG_VEL_RINNOVO];
    if (v_esp < 1) v_esp = 1;
    if (v_esp > 3) v_esp = 3;
    if (v_rinn < 1) v_rinn = 1;
    if (v_rinn > 3) v_rinn = 3;

    regs_[REG_RL_BASE + 0] = is_on ? 1 : 0;
    regs_[REG_RL_BASE + 1] = is_on ? 1 : 0;
    regs_[REG_RL_BASE + 2] = (is_on && is_summer) ? 1 : 0;
    regs_[REG_RL_BASE + 3] = has_alarm ? 1 : 0;

    regs_[REG_AO_BASE + 0] = is_on ? (v_rinn * 333) : 0;
    regs_[REG_AO_BASE + 1] = is_on ? (v_esp * 333) : 0;

    regs_[REG_DI_BASE + 0] = 1;
    regs_[REG_DI_BASE + 1] = has_alarm ? 1 : 0;
  }

  void handle_read_registers(int fd, uint16_t tx_id, uint8_t unit_id,
                             uint8_t func, const uint8_t *pdu, uint16_t pdu_len) {
    if (pdu_len < 5) {
      send_exception(fd, tx_id, unit_id, func, 0x03);
      return;
    }
    uint16_t start_addr = (static_cast<uint16_t>(pdu[1]) << 8) | pdu[2];
    uint16_t count = (static_cast<uint16_t>(pdu[3]) << 8) | pdu[4];
    if (count == 0 || count > 125) {
      send_exception(fd, tx_id, unit_id, func, 0x03);
      return;
    }

    for (uint16_t i = 0; i < count; ++i) {
      if (regs_.find(start_addr + i) == regs_.end()) {
        send_exception(fd, tx_id, unit_id, func, 0x02);
        return;
      }
    }

    uint8_t resp[260];
    uint16_t byte_count = count * 2;
    uint16_t mbap_len = 3 + byte_count;
    resp[0] = (tx_id >> 8) & 0xFF;
    resp[1] = tx_id & 0xFF;
    resp[2] = 0;
    resp[3] = 0;
    resp[4] = (mbap_len >> 8) & 0xFF;
    resp[5] = mbap_len & 0xFF;
    resp[6] = unit_id;
    resp[7] = func;
    resp[8] = static_cast<uint8_t>(byte_count);

    for (uint16_t i = 0; i < count; ++i) {
      uint16_t val = regs_[start_addr + i];
      resp[9 + i * 2] = (val >> 8) & 0xFF;
      resp[10 + i * 2] = val & 0xFF;
    }

    lwip_send(fd, resp, 9 + byte_count, 0);
  }

  void handle_write_single(int fd, uint16_t tx_id, uint8_t unit_id,
                           uint8_t func, const uint8_t *pdu, uint16_t pdu_len) {
    if (pdu_len < 5) {
      send_exception(fd, tx_id, unit_id, func, 0x03);
      return;
    }
    uint16_t addr = (static_cast<uint16_t>(pdu[1]) << 8) | pdu[2];
    uint16_t val = (static_cast<uint16_t>(pdu[3]) << 8) | pdu[4];

    if (regs_.find(addr) == regs_.end()) {
      send_exception(fd, tx_id, unit_id, func, 0x02);
      return;
    }

    regs_[addr] = val;
    update_actuators_from_state();

    uint8_t resp[12] = {
        static_cast<uint8_t>((tx_id >> 8) & 0xFF),
        static_cast<uint8_t>(tx_id & 0xFF),
        0, 0, 0, 6, unit_id, func,
        pdu[1], pdu[2], pdu[3], pdu[4],
    };
    lwip_send(fd, resp, 12, 0);
  }

  void handle_write_multiple(int fd, uint16_t tx_id, uint8_t unit_id,
                             uint8_t func, const uint8_t *pdu, uint16_t pdu_len) {
    if (pdu_len < 6) {
      send_exception(fd, tx_id, unit_id, func, 0x03);
      return;
    }
    uint16_t start_addr = (static_cast<uint16_t>(pdu[1]) << 8) | pdu[2];
    uint16_t count = (static_cast<uint16_t>(pdu[3]) << 8) | pdu[4];
    uint8_t byte_count = pdu[5];

    if (count == 0 || count > 123 || byte_count != count * 2 || pdu_len < 6 + byte_count) {
      send_exception(fd, tx_id, unit_id, func, 0x03);
      return;
    }

    for (uint16_t i = 0; i < count; ++i) {
      if (regs_.find(start_addr + i) == regs_.end()) {
        send_exception(fd, tx_id, unit_id, func, 0x02);
        return;
      }
    }

    for (uint16_t i = 0; i < count; ++i) {
      uint16_t val = (static_cast<uint16_t>(pdu[6 + i * 2]) << 8) | pdu[7 + i * 2];
      regs_[start_addr + i] = val;
    }
    update_actuators_from_state();

    uint8_t resp[12] = {
        static_cast<uint8_t>((tx_id >> 8) & 0xFF),
        static_cast<uint8_t>(tx_id & 0xFF),
        0, 0, 0, 6, unit_id, func,
        pdu[1], pdu[2], pdu[3], pdu[4],
    };
    lwip_send(fd, resp, 12, 0);
  }

  void send_exception(int fd, uint16_t tx_id, uint8_t unit_id,
                      uint8_t func, uint8_t exc_code) {
    uint8_t resp[9] = {
        static_cast<uint8_t>((tx_id >> 8) & 0xFF),
        static_cast<uint8_t>(tx_id & 0xFF),
        0, 0, 0, 3, unit_id,
        static_cast<uint8_t>(func | 0x80),
        exc_code,
    };
    lwip_send(fd, resp, 9, 0);
  }

  uint16_t port_;
  uint8_t slave_id_;
  int listen_fd_{-1};
  ClientSlot clients_[kMaxClients];
  uint32_t request_count_{0};
  std::map<uint16_t, uint16_t> regs_;
};

inline IrsapVmcModbusServer &get_irsap_vmc_server() {
  static IrsapVmcModbusServer instance(502, 1);
  return instance;
}
