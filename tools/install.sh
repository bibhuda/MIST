#!/bin/sh
if [ "$(id -u)" != "0" ]; then
  echo "Run as root to install to /usr/local/bin: sudo ./tools/install.sh"
  exit 1
fi
cp mist /usr/local/bin/mist
chmod +x /usr/local/bin/mist
echo "Installed /usr/local/bin/mist"
