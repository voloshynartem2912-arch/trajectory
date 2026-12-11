#!/data/data/com.termux/files/usr/bin/bash
# После правок: bash push.sh
git add -A
git -c user.name="mod" -c user.email="mod@users.noreply.github.com" commit -qm "update"
git push
echo "Отправлено, сборка пошла во вкладке Actions"
