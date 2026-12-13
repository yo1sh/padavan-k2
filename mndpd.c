name: Build Custom Padavan (AR+EN + VLAN + MikroTik Neighbors)

on:
  workflow_dispatch:
    inputs:
      model:
        description: 'Router Model'
        required: true
        default: 'PSG1218'
      lan_ip:
        description: 'Default Static IP (AP Mode)'
        required: true
        default: '10.0.1.254'
      vlan_id:
        description: 'VLAN ID (on apclii0)'
        required: true
        default: '79'
      identity:
        description: 'MikroTik Neighbors Identity'
        required: true
        default: 'K2-AP-254'

jobs:
  build:
    runs-on: ubuntu-latest
    container: ubuntu:20.04

    steps:
      - name: Checkout Repo
        uses: actions/checkout@v4

      - name: Install Build Dependencies
        run: |
          export DEBIAN_FRONTEND=noninteractive
          apt-get update
          apt-get install -y \
            unzip libtool-bin curl wget cmake gperf gawk flex bison xxd cpio \
            git python3 python3-pip python-docutils gettext automake autopoint texinfo \
            build-essential help2man pkg-config zlib1g-dev libgmp3-dev \
            libmpc-dev libmpfr-dev libncurses5-dev libltdl-dev gcc-multilib
          pip3 install -q deep-translator

      - name: Clone Padavan Source & Prebuilt Toolchain
        run: |
          git clone --depth=1 https://github.com/hanwckf/rt-n56u.git /opt/rt-n56u
          mkdir -p /opt/rt-n56u/toolchain-mipsel/toolchain-3.4.x
          wget -qO /tmp/toolchain.tar.xz \
            https://github.com/hanwckf/padavan-toolchain/releases/download/v1.0/mipsel-linux-uclibc.tar.xz
          tar -xf /tmp/toolchain.tar.xz -C /opt/rt-n56u/toolchain-mipsel/toolchain-3.4.x

      - name: Compile Lightweight MikroTik MNDP Daemon
        run: |
          export PATH="/opt/rt-n56u/toolchain-mipsel/toolchain-3.4.x/bin:$PATH"
          mipsel-linux-uclibc-gcc -Os -s mndpd.c -o /opt/mndpd
          ls -lh /opt/mndpd

      - name: Generate Arabic Dictionary (EN + AR Only)
        run: |
          python3 - << 'EOF'
          from deep_translator import GoogleTranslator

          en_path = "/opt/rt-n56u/trunk/user/www/dict/EN.dict"
          ar_path = "/opt/rt-n56u/trunk/user/www/dict/CN.dict"
          translator = GoogleTranslator(source='en', target='ar')

          with open(en_path, "r", encoding="utf-8", errors="ignore") as f:
              lines = f.readlines()

          vals, raw_map = [], []
          for line in lines:
              if "=" in line and not line.lstrip().startswith("#"):
                  k, v = line.split("=", 1)
                  v_strip = v.strip()
                  if v_strip and len(v_strip) < 200 and "<" not in v_strip and "%" not in v_strip:
                      vals.append(v_strip)
                      raw_map.append((True, len(vals) - 1, k))
                  else:
                      raw_map.append((False, line, None))
              else:
                  raw_map.append((False, line, None))

          translated = list(vals)
          batch_size = 40
          for i in range(0, len(vals), batch_size):
              chunk = vals[i:i+batch_size]
              try:
                  res = translator.translate_batch(chunk)
                  for j, t in enumerate(res):
                      if t:
                          translated[i + j] = t
              except Exception:
                  pass

          with open(ar_path, "w", encoding="utf-8") as f:
              for is_tr, idx_or_line, k in raw_map:
                  if is_tr:
                      f.write(f"{k}={translated[idx_or_line]}\n")
                  else:
                      f.write(idx_or_line)
          EOF

          grep -rl "简体中文" /opt/rt-n56u/trunk/user/www/ | xargs -r sed -i 's/简体中文/العربية/g'

      - name: Apply Default Config (IP 10.0.1.254, DHCP OFF, Open WiFi, VLAN, MNDP)
        run: |
          cd /opt/rt-n56u/trunk
          MODEL="${{ github.event.inputs.model }}"
          LAN_IP="${{ github.event.inputs.lan_ip }}"
          VLAN_ID="${{ github.event.inputs.vlan_id }}"
          IDENTITY="${{ github.event.inputs.identity }}"

          cp "configs/templates/${MODEL}.config" .config

          # الإبقاء على الإنجليزية + العربية فقط وحذف الإضافات الثقيلة
          sed -i 's/^CONFIG_FIRMWARE_INCLUDE_LANG_.*=y/# &/' .config
          echo 'CONFIG_FIRMWARE_INCLUDE_LANG_CN=y' >> .config
          for pkg in SHADOWSOCKS ADBYBY KOOLPROXY VLMCSD KMS ALIDDNS FRPC FRPS TTYD; do
            sed -i "s/^CONFIG_FIRMWARE_INCLUDE_${pkg}=y/# CONFIG_FIRMWARE_INCLUDE_${pkg} is not set/" .config
          done

          # 1) تثبيت الـ IP الافتراضي (10.0.1.254) وإفراغ باسورد الواي فاي في defaults.h
          sed -i "s/#define DEF_LAN_ADDR.*/#define DEF_LAN_ADDR \"${LAN_IP}\"/" user/shared/defaults.h
          sed -i "s/#define DEF_LAN_DHCP_BEG.*/#define DEF_LAN_DHCP_BEG \"10.0.1.10\"/" user/shared/defaults.h
          sed -i "s/#define DEF_LAN_DHCP_END.*/#define DEF_LAN_DHCP_END \"10.0.1.200\"/" user/shared/defaults.h
          sed -i 's/#define DEF_WLAN_2G_PSK.*/#define DEF_WLAN_2G_PSK ""/' user/shared/defaults.h
          sed -i 's/#define DEF_WLAN_5G_PSK.*/#define DEF_WLAN_5G_PSK ""/' user/shared/defaults.h

          # 2) وضع AP + إيقاف DHCP + واي فاي مفتوح بدون باسورد (2.4G و 5G) في defaults.c
          sed -i 's/"sw_mode", "1"/"sw_mode", "3"/g' user/shared/defaults.c
          sed -i 's/"dhcp_enable_x", "1"/"dhcp_enable_x", "0"/g' user/shared/defaults.c
          sed -i 's/"rt_auth_mode", "psk"/"rt_auth_mode", "open"/g' user/shared/defaults.c
          sed -i 's/"wl_auth_mode", "psk"/"wl_auth_mode", "open"/g' user/shared/defaults.c
          sed -i 's/"rt_wpa_mode", "2"/"rt_wpa_mode", "0"/g' user/shared/defaults.c
          sed -i 's/"wl_wpa_mode", "2"/"wl_wpa_mode", "0"/g' user/shared/defaults.c
          sed -i 's/"wl_channel", "0"/"wl_channel", "36"/g' user/shared/defaults.c

          # 3) تضمين برنامج mndpd داخل النظام
          cp /opt/mndpd user/scripts/mndpd
          sed -i '/romfs:/a \	$(ROMFSINST) /opt/mndpd /usr/sbin/mndpd' user/scripts/Makefile

          # 4) حقن تشغيل MikroTik Neighbors والـ VLAN في سكربت الإقلاع الافتراضي
          cat << SCRIPT > /tmp/inject_start.sh
          #!/bin/sh
          killall mndpd 2>/dev/null
          /usr/sbin/mndpd br0 "${IDENTITY}" "${MODEL}" &

          (
            sleep 15
            if ip link show apclii0 >/dev/null 2>&1; then
              vconfig add apclii0 ${VLAN_ID} 2>/dev/null
              ifconfig apclii0.${VLAN_ID} up 2>/dev/null
              brctl addif br0 apclii0.${VLAN_ID} 2>/dev/null
            fi
          ) &
          SCRIPT

          sed -i '/^### Custom user script$/r /tmp/inject_start.sh' user/scripts/mtd_storage.sh

      - name: Build Firmware (.trx)
        run: |
          cd /opt/rt-n56u/trunk
          ./clear_tree
          ./build_firmware
          ls -lh images/*.trx

      - name: Upload Firmware Artifact
        uses: actions/upload-artifact@v4
        with:
          name: Padavan-${{ github.event.inputs.model }}-10.0.1.254-OpenWiFi
          path: /opt/rt-n56u/trunk/images/*.trx
