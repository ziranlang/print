mergeInto(LibraryManager.library, {
  $zxPrintFrame: { close: null },
  zx_print_table__deps: ["$zxPrintFrame"],
  zx_print_table(pointer, length) {
    if (!navigator.userActivation?.isActive) {
      return 0;
    }
    const frame = document.createElement("iframe");
    const close = () => {
      frame.remove();
      if (zxPrintFrame.close === close) {
        zxPrintFrame.close = null;
      }
    };
    try {
      const units = HEAPU16.subarray(pointer >> 1, (pointer >> 1) + length);
      const plan = JSON.parse(new TextDecoder("utf-16le").decode(units));
      frame[Symbol.for("ziran.web.hostNode")] = true;
      frame.setAttribute("aria-hidden", "true");
      frame.style.cssText =
        "position:fixed;width:1px;height:1px;opacity:0;pointer-events:none";
      zxPrintFrame.close?.();
      zxPrintFrame.close = close;
      document.body.append(frame);
      const doc = frame.contentDocument;
      doc.title = plan.title;
      const style = doc.createElement("style");
      style.textContent = `
        @page { size: ${plan.width}pt ${plan.height}pt; margin: 0 }
        body { margin: 0; font-family: sans-serif }
        section { position: relative; height: ${plan.height - 1}pt; break-after: page }
        section:last-child { break-after: auto }
        div { position: absolute; overflow: hidden; white-space: pre;
              padding: 2pt 3pt; box-sizing: border-box }
        div + div { border: 0.5pt solid #aaa }`;
      doc.head.append(style);
      for (const page of plan.pages) {
        const sheet = doc.createElement("section");
        for (let i = 0; i < page.length; i += 6) {
          const box = doc.createElement("div");
          box.style.cssText = `left:${page[i]}pt;top:${page[i + 1]}pt;
            width:${page[i + 2]}pt;height:${page[i + 3]}pt;font-size:${page[i + 4]}pt`;
          box.textContent = page[i + 5];
          sheet.append(box);
        }
        doc.body.append(sheet);
      }
      frame.contentWindow.addEventListener("afterprint", close, { once: true });
      frame.contentWindow.print();
      return 1;
    } catch {
      close();
      return 0;
    }
  },
  zx_print_preview__deps: ["$FS", "$UTF8ToString", "$zxPrintFrame"],
  zx_print_preview(pathPointer, titlePointer) {
    if (!navigator.userActivation?.isActive) {
      return 0;
    }
    const path = UTF8ToString(pathPointer);
    let url;
    let frame;
    const close = () => {
      frame?.remove();
      if (url) {
        URL.revokeObjectURL(url);
      }
      if (zxPrintFrame.close === close) {
        zxPrintFrame.close = null;
      }
    };
    try {
      const info = FS.stat(path);
      if (!FS.isFile(info.mode) || info.size > 64 * 1024 * 1024) {
        return 0;
      }
      const pdf = new Blob([FS.readFile(path)], { type: "application/pdf" });
      url = URL.createObjectURL(pdf);
      frame = document.createElement("iframe");
      frame[Symbol.for("ziran.web.hostNode")] = true;
      frame.title = UTF8ToString(titlePointer);
      frame.setAttribute("aria-hidden", "true");
      frame.style.cssText =
        "position:fixed; width:1px; height:1px; opacity:0; pointer-events:none";
      frame.addEventListener(
        "load",
        () => {
          const viewer = frame.contentWindow;
          if (!viewer) {
            close();
            return;
          }
          try {
            viewer.addEventListener("afterprint", close, { once: true });
            viewer.print();
          } catch {
            close();
          }
        },
        { once: true }
      );
      frame.addEventListener("error", close, { once: true });
      frame.src = url;
      zxPrintFrame.close?.();
      zxPrintFrame.close = close;
      document.body.append(frame);
      return 1;
    } catch {
      close();
      return 0;
    }
  }
});
