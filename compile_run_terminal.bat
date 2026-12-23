::Run a terminal inside the latest RTK LoRa v4 build image (the US images are in /ci_out, the source in /src)
docker run --rm -it -e TERM=xterm-256color rtk_lora_v4:latest /bin/bash
