#!/bin/bash
# 20 pasadas DTX de 10 s con EST después de cada una; corta si la UI deja de avanzar.
B="$(dirname "$0")/banco.py"
N=${1:-20}
python3 $B EST 3
for i in $(seq 1 $N); do
    echo "--- pasada $i"
    python3 $B "DTX s=10 tone=1000" 3
    sleep 11
    r=$(python3 $B EST 3); echo "$r"
    age=$(echo "$r" | sed -n 's/.* ui=[0-9]* hace=\([0-9]*\)ms.*/\1/p')
    if [ -n "$age" ] && [ "$age" -gt 1000 ]; then
        echo "*** UI CONGELADA (hace ${age} ms)"; sleep 2; python3 $B EST 3; python3 $B DS 3; exit 1
    fi
    sleep 2
done
python3 $B DS 3
echo "Fin sin congelamiento"
