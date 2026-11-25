#!/usr/bin/env python3
"""
UserPromptSubmit hook: kullanicinin her prompt'unu docs/prompt_log_raw.md
dosyasina zaman damgasi ve sira numarasiyla ekler.

Not: Bu hook'un stdout ciktisi Claude'un baglamina eklenir, bu yuzden
script hicbir sey yazdirmaz. Hata olsa bile prompt'u engellememek icin
her zaman 0 ile cikar.
"""
import json
import os
import re
import sys
from datetime import datetime


def main() -> None:
    try:
        # Windows'ta sys.stdin varsayilan olarak yerel kod sayfasiyla (cp1254)
        # cozulur; Claude Code ise UTF-8 gonderir. Baytlari kendimiz cozuyoruz,
        # yoksa Turkce harfler bozulur.
        data = json.loads(sys.stdin.buffer.read().decode("utf-8") or "{}")
    except Exception:
        return

    prompt = (data.get("prompt") or "").strip()
    if not prompt:
        return
    # Arka plan gorevi bittiginde ya da bir yardimci ajan rapor verdiginde Claude
    # Code'un urettigi sistem mesajlari kullanici prompt'u degildir; gunluge yazilmaz.
    if prompt.startswith(("<task-notification>", "<agent-message", "<system-reminder")):
        return

    project_dir = os.environ.get("CLAUDE_PROJECT_DIR") or data.get("cwd") or os.getcwd()
    log_dir = os.path.join(project_dir, "docs")
    os.makedirs(log_dir, exist_ok=True)
    log_path = os.path.join(log_dir, "prompt_log_raw.md")

    # Sira numarasi: dosyadaki son "## #NNN" basligindan devam et
    next_no = 1
    if os.path.exists(log_path):
        with open(log_path, encoding="utf-8") as f:
            nums = re.findall(r"^## #(\d+)", f.read(), flags=re.MULTILINE)
        if nums:
            next_no = int(nums[-1]) + 1
    else:
        with open(log_path, "w", encoding="utf-8") as f:
            f.write("# Ham prompt kaydi\n\n"
                    "Bu dosya `.claude/hooks/log_prompt.py` tarafindan otomatik "
                    "doldurulur. Elle duzenleme.\n\n")

    stamp = datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    session = (data.get("session_id") or "")[:8]
    # Prompt icinde ``` varsa blok bozulmasin diye ~~~~ kullan
    entry = (f"## #{next_no:03d} — {stamp} (oturum {session})\n\n"
             f"~~~~text\n{prompt}\n~~~~\n\n")

    with open(log_path, "a", encoding="utf-8") as f:
        f.write(entry)


if __name__ == "__main__":
    try:
        main()
    except Exception:
        pass
    sys.exit(0)
