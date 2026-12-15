"use strict";
const $ = (s, r = document) => r.querySelector(s);
const $$ = (s, r = document) => [...r.querySelectorAll(s)];

// Panneau Calques de l'ouverture
const panel = $("#layers");
if (panel) {
  const state = {};
  for (const id of ["type", "hue", "fly", "bg"]) state[id] = { on: true, opacity: 100, blend: "normal", el: $(`[data-target=${id}]`) };
  let current = "fly", hue = 0;
  const blend = $("#blend"), opacity = $("#opacity"), hueIn = $("#hue");

  const draw = () => {
    for (const [id, l] of Object.entries(state)) {
      if (id === "hue") { // calque de réglage : il agit sur ce qui est dessous
        l.el.style.filter = l.on && hue ? `hue-rotate(${hue * l.opacity / 100}deg)` : "";
      } else {
        l.el.style.opacity = l.on ? l.opacity / 100 : 0;
        l.el.style.mixBlendMode = l.blend;
        l.el.style.pointerEvents = l.on ? "" : "none";
      }
    }
    $("#opacity-v").textContent = `${opacity.value} %`;
    $("#hue-v").textContent = hue;
  };
  const select = id => {
    current = id;
    $$("li", panel).forEach(li => { const on = li.dataset.layer === id; li.classList.toggle("on", on); $(".name", li).setAttribute("aria-pressed", on); });
    const l = state[id];
    $("#row-hue").hidden = id !== "hue";
    $("#row-blend").hidden = id === "hue";
    blend.value = l.blend; blend.disabled = opacity.disabled = id === "bg"; // l'arrière-plan est verrouillé
    opacity.value = l.opacity;
    draw();
  };
  panel.addEventListener("click", e => {
    const li = e.target.closest("li"); if (!li) return;
    const eye = e.target.closest(".eye"), id = li.dataset.layer;
    if (eye) { state[id].on = !state[id].on; eye.setAttribute("aria-pressed", state[id].on); draw(); }
    else select(id);
  });
  blend.addEventListener("input", () => { state[current].blend = blend.value; draw(); });
  opacity.addEventListener("input", () => { state[current].opacity = +opacity.value; draw(); });
  hueIn.addEventListener("input", () => { hue = +hueIn.value; draw(); });
  select("fly");

  // Outil Déplacement : le papillon se glisse
  const fly = state.fly.el; let from = null, x = 0, y = 0;
  fly.addEventListener("pointerdown", e => { if (e.button) return; from = [e.clientX - x, e.clientY - y]; fly.setPointerCapture(e.pointerId); select("fly"); });
  fly.addEventListener("pointermove", e => {
    if (!from) return;
    x = e.clientX - from[0]; y = e.clientY - from[1];
    fly.style.setProperty("--dx", `${x}px`); fly.style.setProperty("--dy", `${y}px`);
  });
  for (const t of ["pointerup", "pointercancel"]) fly.addEventListener(t, () => { from = null; });
}

// Avant / après
const compare = $(".compare");
if (compare) $("input", compare).addEventListener("input", e => compare.style.setProperty("--x", `${e.target.value}%`));

// Galerie de filtres
const list = $(".fx-list");
if (list) list.addEventListener("click", e => {
  const b = e.target.closest("button"); if (!b) return;
  $$("button", list).forEach(o => o.setAttribute("aria-pressed", o === b));
  const img = $("#fx");
  img.src = `${list.dataset.root}img/filters/${b.dataset.fx}.webp`;
  img.alt = `${list.dataset.alt} ${b.textContent}`;
});

// Téléchargement : liens directs de la dernière version (sans réponse de GitHub, les liens mènent à sa page)
const files = $$("[data-asset]");
if (files.length) {
  const ua = navigator.userAgent, phone = /Android|iPhone|iPad/.test(ua);
  const os = phone ? null : /Windows/.test(ua) ? ["Windows", "-setup.exe"] : /Linux/.test(ua) ? ["Linux", ".AppImage"] : null;
  const cta = $("#cta"), mine = os && files.find(a => a.dataset.asset === os[1]);
  if (mine) { cta.textContent = `${cta.dataset.for} ${os[0]}`; mine.parentElement.classList.add("mine"); }
  fetch("https://api.github.com/repos/Antidote1911/imagine/releases/latest").then(r => r.ok ? r.json() : Promise.reject()).then(rel => {
    for (const a of files) {
      const f = rel.assets.find(f => f.name.endsWith(a.dataset.asset)); if (!f) continue;
      a.href = f.browser_download_url;
      $("small", a).textContent = `${Math.round(f.size / 1e6)} ${document.documentElement.lang === "fr" ? "Mo" : "MB"}`;
      if (a === mine) cta.href = a.href;
    }
    const v = $("#version"); v.textContent = `${v.dataset.label} ${rel.tag_name.replace(/^v/, "")}`;
  }).catch(() => {});
}
