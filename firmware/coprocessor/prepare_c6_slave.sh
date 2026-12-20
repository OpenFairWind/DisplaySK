#!/bin/sh
# Prepare the ESP-Hosted slave for an Olimex ESP32-C6-DevKit-Lipo on the
# ESP32-P4-PC's UEXT ribbon (profile olimex_p4_pc_c6).
#
# Run from firmware/ after a P4 build, so managed_components holds the same
# esp_hosted version as the P4 firmware:
#   sh coprocessor/prepare_c6_slave.sh            # -> build/c6-hosted/slave
#   cd build/c6-hosted/slave
#   idf.py set-target esp32c6 && idf.py build
#   idf.py -p /dev/cu.usbserial-XXXX flash        # the C6's own USB port
set -e
here=$(cd "$(dirname "$0")" && pwd)
src=${1:-managed_components/espressif__esp_hosted}
dst=${2:-build/c6-hosted}
[ -d "$src/slave" ] || { echo "no $src/slave: build the P4 firmware first" >&2; exit 1; }
rm -rf "$dst"; mkdir -p "$dst"
cp -R "$src/slave" "$src/common" "$dst/"
cat "$here/olimex_c6_uext.defaults" >> "$dst/slave/sdkconfig.defaults.esp32c6"
cp "$here/c6_host_reset.c" "$dst/slave/main/"
m="$dst/slave/main/CMakeLists.txt"
awk '/^register_component\(\)$/ {
  print "list(APPEND COMPONENT_SRCS c6_host_reset.c)"; print
  print "target_link_libraries(${COMPONENT_LIB} INTERFACE \"-u mast_c6_host_reset_link\")"; next
} { print }' "$m" > "$m.new"
grep -q c6_host_reset.c "$m.new" || { echo "could not hook c6_host_reset.c into $m" >&2; exit 1; }
mv "$m.new" "$m"
echo "slave ready in $dst/slave"
