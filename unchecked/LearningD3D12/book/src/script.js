for (const button of document.querySelectorAll(".copy")) {
  button.addEventListener("click", async () => {
    const code = button.closest("figure").querySelector("code");
    // 表示中の文字列をそのまま使う。変更行の印はCSSなので混ざらない。
    const text = code.textContent + "\n";
    let done = true;
    try {
      await navigator.clipboard.writeText(text);
    } catch {
      const area = document.createElement("textarea");
      area.value = text;
      document.body.append(area);
      area.select();
      done = document.execCommand("copy");
      area.remove();
    }
    button.textContent = done ? "コピーしました" : "コピーできません";
    setTimeout(() => (button.textContent = "コピー"), 1600);
  });
}
// 記入欄とチェックリストを、このブラウザーの中にだけ保存する。
for (const field of document.querySelectorAll("[data-save]")) {
  const key = location.pathname.split("/").pop() + ":" + field.dataset.save;
  const box = field.type === "checkbox";
  try {
    const saved = localStorage.getItem(key);
    if (saved !== null) box ? (field.checked = saved === "1") : (field.value = saved);
    field.addEventListener("input", () => localStorage.setItem(key, box ? (field.checked ? "1" : "0") : field.value));
  } catch {}
}
if (matchMedia("(max-width: 62rem)").matches) document.getElementById("toc").open = false;
