#!/data/data/com.termux/files/usr/bin/sh
# Filtra um log de execução já exportado pelo Peanuts Native. Não requer ADB, rede ou root.
set -eu
if [ "$#" -ne 1 ] || [ ! -r "$1" ]; then
  printf '%s\n' 'Uso: sh filtrar-peanuts.sh /caminho/da/execucao.log' >&2
  exit 1
fi
LC_ALL=C awk '
/\[nxlaunch\] env DM_(BUILD_COMMIT|RES_SCALE|VK_PRESENT_SGSR)=/ ||
/\[dm\] \[vk\] (tdk:|temporal:|res scale:|feedback loop:|depth feedback loop|pace up to frame|fps:|SGSR 1 |DLSS stand-in|image cache limit|NDSR upscaler)/ ||
/\[dm\] \[RED\] vk: (temporal grid:|res scale:|texture ID [0-9]+ beyond the table|VK_ERROR_DEVICE_LOST)/ {
    if (index($0,"/storage/") || index($0,"/data/") || index($0,"/sdcard/")) next
    sub(/^.*\[nxlaunch\] env /,"")
    sub(/^.*\[dm\] /,"")
    print
    if ($0 ~ /passes per frame/) n++
}
END {if (!n) print "Sem estatísticas de escala. Verifique se a escala está ativa e se o jogo passou de 300 quadros." > "/dev/stderr"}
' < "$1"
