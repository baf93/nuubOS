# KOReader (EPUB reader, 4.14): a third-party application under its own
# name, like Steam Link. The image ships no copy: portsd downloads the
# official release from GitHub on the user's request (GET, see portsd.c)
# into /userdata/apps/koreader, and starts it with the image's launcher.
ID=koreader
NAME=KOReader
ICON=icons/koreader.png
ORDER=15
GET=github:koreader/koreader:koreader-linux-arm64-*.tar.xz:lib/koreader
EXEC=/usr/lib/nuubos/apps/koreader.sh
ACCESS=books,config
