set -eu
cd "$(dirname "$0")/.."
bin=$(mktemp)
trap 'rm -f "$bin"' EXIT
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=undefined -Ifirmware/main tests/replay.c firmware/main/core.c -lm -o "$bin"
"$bin"
gcc -Wall -Werror -Ifirmware/main tests/queue.c -o "$bin"
"$bin"
gcc -Wall -Werror -Ifirmware/main tests/faults.c firmware/main/core.c -lm -o "$bin"
"$bin"
gcc -Wall -Werror -Ifirmware/main tests/config_permission.c -o "$bin"
"$bin"
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=undefined -Ifirmware/main tests/drift.c firmware/main/core.c -lm -o "$bin"
"$bin"
