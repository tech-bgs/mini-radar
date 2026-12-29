#!/bin/zsh
cd "$(dirname "$0")"
if curl -s -o /dev/null --max-time 1 http://localhost:3005/; then open http://localhost:3005; exit; fi
(sleep 1; open http://localhost:3005) &
echo "레이더가 켜졌어요. 끄려면 이 창을 닫으세요."
exec python3 server.py
