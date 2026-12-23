::Compiles the RTK LoRa v4 US images locally with Docker (the same Dockerfile as the GitHub non-release build).
::The images land in .\ci_out\LoRaSerial, .\ci_out\NUCLEO and .\ci_out\Torch_FacetFP.
::The first build downloads arduino-cli, the board cores and RadioLib (several minutes); later builds reuse
::them from the cache and only recompile the firmware (--no-cache-filter deployment).
::Uncomment "docker builder prune -f" below to clear the build cache
::docker builder prune -f
docker build -t rtk_lora_v4 --progress=plain --no-cache-filter deployment .
if errorlevel 1 exit /b 1
if exist ci_out rmdir /s /q ci_out
docker create --name=rtk_lora_v4_out rtk_lora_v4:latest
docker cp rtk_lora_v4_out:/ci_out .
docker container rm rtk_lora_v4_out
dir /s /b ci_out
