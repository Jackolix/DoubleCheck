document.documentElement.classList.add("js");

// Homepage, "What happens at a sign-in": one button per way to sign in.
const buttons = document.querySelector(".ways");
if (buttons) {
  const ways = [...document.querySelectorAll(".way")];
  const show = (way) => {
    for (const other of ways) other.hidden = other !== way;
    for (const button of buttons.children) {
      button.setAttribute("aria-pressed", String(button.dataset.way === way.id));
    }
  };
  for (const way of ways) {
    const button = document.createElement("button");
    button.type = "button";
    button.dataset.way = way.id;
    button.textContent = way.querySelector("h3").textContent;
    button.addEventListener("click", () => show(way));
    buttons.append(button);
  }
  show(ways[0]);
}

// Copy buttons. The clipboard is only available over HTTPS and on localhost.
for (const command of document.querySelectorAll(".command")) {
  if (!navigator.clipboard) break;
  const button = document.createElement("button");
  button.type = "button";
  button.textContent = "Copy";
  button.setAttribute("aria-live", "polite");
  button.addEventListener("click", async () => {
    try {
      await navigator.clipboard.writeText(command.querySelector("pre").textContent.trimEnd());
      button.textContent = "Copied";
    } catch {
      button.textContent = "Copy failed";
    }
    setTimeout(() => (button.textContent = "Copy"), 2000);
  });
  command.append(button);
}

// Wiki: on a phone the list of pages starts closed, so the page comes first.
if (matchMedia("(max-width: 800px)").matches) {
  document.querySelector(".side details")?.removeAttribute("open");
}

// Wiki: search. search.json has one entry per section of every page.
const results = document.querySelector(".results");
if (results) {
  const base = document.body.dataset.wiki;
  const input = document.querySelector("#q");
  const article = document.querySelector("article");
  let index;

  const find = (sections, query) => {
    const words = query.toLowerCase().split(/\s+/).filter(Boolean);
    const found = [];
    for (const section of sections) {
      const heading = section.heading.toLowerCase();
      const page = section.page.toLowerCase();
      const text = section.text.toLowerCase();
      let score = 0;
      for (const word of words) {
        const points = (heading.includes(word) ? 10 : 0) + (page.includes(word) ? 4 : 0) + (text.includes(word) ? 1 : 0);
        if (!points) {
          score = 0;
          break;
        }
        score += points;
      }
      // Decision records explain why, the guides how: guides first.
      if (section.url.startsWith("adr/")) score /= 4;
      if (score) found.push({ ...section, score });
    }
    return { words, found: found.sort((a, b) => b.score - a.score).slice(0, 20) };
  };

  // The text around the first word that was found, with that word marked.
  const excerpt = (text, words) => {
    const span = document.createElement("span");
    const places = words.map((word) => [text.toLowerCase().indexOf(word), word.length]).filter(([at]) => at >= 0);
    const [at, length] = places.sort((a, b) => a[0] - b[0])[0] ?? [0, 0];
    const start = at < 60 ? 0 : text.indexOf(" ", at - 60) + 1;
    const space = text.indexOf(" ", at + 120);
    const end = space < 0 ? text.length : space;
    const mark = document.createElement("mark");
    mark.textContent = text.slice(at, at + length);
    span.append(start ? "… " : "", text.slice(start, at), mark, text.slice(at + length, end), end < text.length ? " …" : "");
    return span;
  };

  const search = async () => {
    const query = input.value.trim();
    results.hidden = !query;
    article.hidden = Boolean(query);
    if (!query) return;
    const title = document.createElement("h1");
    try {
      index ??= fetch(`${base}search.json`).then((response) => {
        if (!response.ok) throw new Error(response.statusText);
        return response.json();
      });
      const { words, found } = find(await index, query);
      if (query !== input.value.trim()) return;
      title.textContent = found.length ? `Results for “${query}”` : `Nothing found for “${query}”`;
      const list = document.createElement("ul");
      for (const section of found) {
        const item = document.createElement("li");
        const link = document.createElement("a");
        const heading = document.createElement("b");
        link.href = base + section.url;
        link.addEventListener("click", () => {
          // A result on this very page only changes the anchor.
          input.value = "";
          search();
        });
        heading.textContent = section.heading || section.page;
        link.append(heading, section.heading ? ` in ${section.page}` : "", document.createElement("br"), excerpt(section.text, words));
        item.append(link);
        list.append(item);
      }
      results.replaceChildren(title, list);
    } catch {
      index = undefined;
      title.textContent = "The search could not be loaded. Try again.";
      results.replaceChildren(title);
    }
  };

  input.addEventListener("input", search);
  input.form.addEventListener("submit", (event) => {
    event.preventDefault();
    search();
  });
  input.value = new URLSearchParams(location.search).get("q") ?? "";
  if (input.value) search();
}

// Wiki: diagrams. mermaid.min.js is only loaded on pages that have one.
if (window.mermaid) {
  const color = (name) => getComputedStyle(document.documentElement).getPropertyValue(name).trim();
  window.mermaid.initialize({
    startOnLoad: false,
    theme: "base",
    fontFamily: getComputedStyle(document.body).fontFamily,
    themeVariables: {
      background: color("--bg"),
      primaryColor: color("--band"),
      primaryTextColor: color("--ink"),
      primaryBorderColor: color("--strong"),
      secondaryColor: color("--control"),
      tertiaryColor: color("--bg"),
      lineColor: color("--muted"),
      textColor: color("--ink"),
      noteBkgColor: color("--band"),
      noteTextColor: color("--ink"),
      noteBorderColor: color("--line"),
    },
  });
  let number = 0;
  for (const diagram of document.querySelectorAll("pre.mermaid")) {
    try {
      const { svg } = await window.mermaid.render(`diagram-${number++}`, diagram.textContent);
      const figure = document.createElement("div");
      figure.className = "mermaid";
      figure.innerHTML = svg;
      diagram.replaceWith(figure);
    } catch (error) {
      console.error(error); // the diagram's source stays readable
    }
  }
}
