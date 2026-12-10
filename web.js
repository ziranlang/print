mergeInto(LibraryManager.library, {
  $zxPrintFrame: { close: null },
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
