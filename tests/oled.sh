set -eu
cd "$(dirname "$0")/.."
mkdir -p docs/oled
bin=$(mktemp)
trap 'rm -f "$bin"' EXIT
gcc -Wall -Wextra -Werror -DHOST_UI -fsanitize=undefined -Ifirmware/main tests/display.c firmware/main/ui.c firmware/main/core.c -lm -o "$bin"
(cd docs/oled && "$bin")
python3 tests/preview.py
gcc -Wall -Wextra -Werror -DHOST_UI -Ifirmware/main tests/ssd_trace.c firmware/main/ui.c -o "$bin"
"$bin"
