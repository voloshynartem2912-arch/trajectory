#!/data/data/com.termux/files/usr/bin/bash
# Запуск: bash setup.sh ТВОЙНИК
set -e
NICK="${1:?Укажи ник: bash setup.sh ТВОЙНИК}"
pkg install -y git gh
sed -i "s/nick/$NICK/g" mod.json
git init -q 2>/dev/null || true
git add -A
git -c user.name="$NICK" -c user.email="$NICK@users.noreply.github.com" commit -qm "first build" || true
gh auth status >/dev/null 2>&1 || gh auth login
gh repo create trajectory --public --source=. --push
echo "Готово! Открой github.com/$NICK/trajectory/actions"
