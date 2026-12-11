// Aggregate translation-unit check: every chapter implementation header must
// coexist in a single translation unit without ODR violations, macro clashes,
// or redefinition warnings. The per-chapter tests prove behaviour; this test
// proves the headers compose.
#include "boot/linker.hpp"
#include "boot/startup.hpp"

#include "hal/ch02_mmio_patterns.hpp"
#include "hal/ch03_nvic_fault.hpp"
#include "hal/ch04_dma_spsc.hpp"
#include "hal/ch05_pwm_pid.hpp"
#include "hal/ch06_hfsm_wdt.hpp"

#include "rtos/ch07_mini_kernel.hpp"
#include "rtos/ch08_rta_profiler.hpp"
#include "rtos/ch09_zero_copy_pool.hpp"
#include "rtos/ch10_safety_supervisor.hpp"

#include "can/ch11_bit_timing_calc.hpp"
#include "can/ch12_fdcan_driver.hpp"
#include "can/ch13_busoff_gatekeeper.hpp"
#include "can/ch14_dbc_codec.hpp"

#include "proto/ch15_j1939_stack.hpp"
#include "proto/ch16_canopen_stack.hpp"

#include "boot/ch17_isotp_bootloader.hpp"

#include "serial/ch18_uart_rs485.hpp"
#include "serial/ch19_modbus.hpp"
#include "serial/ch20_spi_qspi.hpp"
#include "serial/ch21_i2c_i3c.hpp"
#include "serial/ch22_onewire_lin_sent.hpp"

#include "fieldbus/ch23_profibus.hpp"
#include "fieldbus/ch24_devicenet.hpp"
#include "fieldbus/ch25_hart.hpp"
#include "fieldbus/ch26_bacnet_mstp.hpp"
#include "fieldbus/ch27_isobus.hpp"

#include "eth/ch28_mac_ptp.hpp"
#include "eth/ch29_ethercat.hpp"
#include "eth/ch30_profinet.hpp"
#include "eth/ch31_ethernet_ip.hpp"
#include "eth/ch32_tsn_opcua.hpp"

#include "auto_net/ch33_flexray.hpp"
#include "auto_net/ch34_someip_doip.hpp"
#include "safety/ch35_black_channel.hpp"
#include "wireless/ch36_ble_lora.hpp"
#include "eth/ch37_protocol_gateway.hpp"

#include "test_support.hpp"

int main() {
  return embedded::test::finish("test_all_headers");
}
