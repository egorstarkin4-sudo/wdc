/**
 * WDC Control Center (Right Shift GUI) — Ember Matte Obsidian Edition
 * Live controls for Taskbar, Clock, Dynamic Island, Media Widget, Folders, Typography & Theme.
 */
(function () {
  'use strict';

  const isWebView2 = window.chrome && window.chrome.webview;
  function postToHost(msg) {
    if (isWebView2) window.chrome.webview.postMessage(msg);
  }

  let isOpen = false;
  let isAnimatingClose = false;
  let ccLiquidGlass = false;
  let ccJellyEnabled = true;
  let ccSoundsEnabled = true;
  let ccSize = 'medium';
  let ccExplorerTransparency = 0; // 0%..20% прозрачность Проводника Windows
  let ccWinterTheme = false;
  let ccHotkeyVk = 0xA1; // VK_RSHIFT
  let ccHotkeyLabel = 'RShift';
  let isCapturingHotkey = false;
  let ccJellyBody = null;
  let uiAudioCtx = null;

  function playToggleSound(isOn) {
    if (!ccSoundsEnabled) return;
    try {
      const AudioCtx = window.AudioContext || window.webkitAudioContext;
      if (!AudioCtx) return;
      if (!uiAudioCtx) uiAudioCtx = new AudioCtx();
      if (uiAudioCtx.state === 'suspended') uiAudioCtx.resume();

      const now = uiAudioCtx.currentTime;
      const osc = uiAudioCtx.createOscillator();
      const gain = uiAudioCtx.createGain();
      osc.type = isOn ? 'sine' : 'triangle';

      if (isOn) {
        // Приятный мягкий восходящий стеклянный щелчок (ON)
        osc.frequency.setValueAtTime(480, now);
        osc.frequency.exponentialRampToValueAtTime(760, now + 0.085);
        gain.gain.setValueAtTime(0.001, now);
        gain.gain.linearRampToValueAtTime(0.11, now + 0.012);
        gain.gain.exponentialRampToValueAtTime(0.0008, now + 0.125);
        osc.connect(gain);
        gain.connect(uiAudioCtx.destination);
        osc.start(now);
        osc.stop(now + 0.13);
      } else {
        // Приглушённый мягкий нисходящий клик (OFF)
        osc.frequency.setValueAtTime(520, now);
        osc.frequency.exponentialRampToValueAtTime(300, now + 0.08);
        gain.gain.setValueAtTime(0.001, now);
        gain.gain.linearRampToValueAtTime(0.095, now + 0.01);
        gain.gain.exponentialRampToValueAtTime(0.0008, now + 0.105);
        osc.connect(gain);
        gain.connect(uiAudioCtx.destination);
        osc.start(now);
        osc.stop(now + 0.11);
      }
    } catch (_) {}
  }

  function applyCcVisualOptions() {
    if (winEl) {
      winEl.classList.toggle('cc-liquid-glass', ccLiquidGlass);
    }
    if (backdrop) {
      backdrop.classList.toggle('cc-liquid-glass-backdrop', ccLiquidGlass);
    }
    window.WDC_JELLY_ENABLED = ccJellyEnabled;
    try {
      localStorage.setItem('wdc_cc_liquid_glass', ccLiquidGlass ? '1' : '0');
      localStorage.setItem('wdc_cc_jelly', ccJellyEnabled ? '1' : '0');
      localStorage.setItem('wdc_cc_sounds', ccSoundsEnabled ? '1' : '0');
    } catch (_) {}
  }

  let ccCustomPos = null;

  function centerControlCenterWindow() {
    if (!winEl) return;
    if (ccCustomPos) {
      const w = winEl.offsetWidth || 880;
      const h = winEl.offsetHeight || 600;
      const clampedX = Math.max(12, Math.min(window.innerWidth - w - 12, ccCustomPos.x));
      const clampedY = Math.max(12, Math.min(window.innerHeight - h - 12, ccCustomPos.y));
      winEl.style.left = `${clampedX}px`;
      winEl.style.top = `${clampedY}px`;
    } else {
      const w = winEl.offsetWidth || Math.min(880, window.innerWidth - 48);
      const h = winEl.offsetHeight || Math.min(600, window.innerHeight - 64);
      winEl.style.left = `${Math.max(12, Math.round((window.innerWidth - w) / 2))}px`;
      winEl.style.top = `${Math.max(12, Math.round((window.innerHeight - h) / 2))}px`;
    }
  }

  function setupControlCenterDragging() {
    if (!winEl) return;
    let dragging = false;
    let startX = 0, startY = 0;
    let initLeft = 0, initTop = 0;
    let moved = false;

    // Интерактивный блик Liquid Glass за курсором
    winEl.addEventListener('pointermove', (e) => {
      if (!ccLiquidGlass) return;
      const r = winEl.getBoundingClientRect();
      if (r.width > 0 && r.height > 0) {
        winEl.style.setProperty('--lg-mx', `${((e.clientX - r.left) / r.width * 100).toFixed(1)}%`);
        winEl.style.setProperty('--lg-my', `${((e.clientY - r.top) / r.height * 100).toFixed(1)}%`);
      }
    });

    winEl.addEventListener('pointerdown', (e) => {
      if (e.button !== 0) return;
      if (e.target.closest('button, input, label, select, textarea, .wdc-cc-switch, .wdc-cc-seg-btn, .wdc-cc-swatch, .wdc-cc-nav-btn, .wdc-cc-module-dot-row')) {
        return;
      }

      dragging = true;
      moved = false;
      startX = e.clientX;
      startY = e.clientY;
      initLeft = parseFloat(winEl.style.left) || winEl.getBoundingClientRect().left;
      initTop = parseFloat(winEl.style.top) || winEl.getBoundingClientRect().top;

      try { winEl.setPointerCapture(e.pointerId); } catch (_) {}

      const onMove = (me) => {
        if (!dragging) return;
        const dx = me.clientX - startX;
        const dy = me.clientY - startY;
        if (!moved && Math.hypot(dx, dy) > 4) {
          moved = true;
          winEl.classList.add('is-dragging');
          if (ccJellyEnabled && ccJellyBody) {
            ccJellyBody.startDrag(me.clientX, me.clientY);
          }
        }
        if (moved) {
          const maxX = Math.max(12, window.innerWidth - winEl.offsetWidth - 12);
          const maxY = Math.max(12, window.innerHeight - winEl.offsetHeight - 12);
          const nx = Math.max(12, Math.min(maxX, initLeft + dx));
          const ny = Math.max(12, Math.min(maxY, initTop + dy));
          winEl.style.left = `${nx}px`;
          winEl.style.top = `${ny}px`;
          ccCustomPos = { x: nx, y: ny };
          if (ccJellyEnabled && ccJellyBody) {
            ccJellyBody.updateDrag(me.clientX, me.clientY);
          }
        }
      };

      const onUp = (ue) => {
        if (!dragging) return;
        dragging = false;
        window.removeEventListener('pointermove', onMove);
        window.removeEventListener('pointerup', onUp);
        window.removeEventListener('pointercancel', onUp);
        try { if (ue && ue.pointerId) winEl.releasePointerCapture(ue.pointerId); } catch (_) {}
        if (moved) {
          winEl.classList.remove('is-dragging');
          if (ccJellyEnabled && ccJellyBody) {
            ccJellyBody.endDrag();
          }
        }
      };

      window.addEventListener('pointermove', onMove, { passive: false });
      window.addEventListener('pointerup', onUp);
      window.addEventListener('pointercancel', onUp);
    });
  }

  function pulseCcJelly(strong = false) {
    if (!ccJellyEnabled || !ccJellyBody) return;
    ccJellyBody.impulse(strong ? 0.85 : 0.45, strong ? -0.7 : -0.38, 0, 0);
  }

  let taskbarVisible = true;
  let taskbarCfg = {
    replaceWindowsTaskbar: true,
    autohide: false,
    alignment: 'left',
    trayPosition: 'right',
    bottomMargin: 8,
    accentColor: '#007AFF',
    showStart: true,
    showSearch: true,
    showWeather: true,
    showBattery: true,
    showVolume: true,
    showClock: true,
    showDesktopButton: true
  };

  const FONT_DESCRIPTIONS = {
    inter: 'Inter — стандартный системный шрифт WDC',
    combo: 'Golos Text (UI) + Literata (Headings & Accents) + Montserrat ExtraBold (Branding)',
    mono: 'JetBrains Mono — моноширинный технический стиль',
    rounded: 'Nunito — мягкий округлый шрифт',
    pixel: 'Silkscreen — пиксельный ретро-стиль'
  };

  const PAGE_TITLES = {
    overview: 'Обзор',
    taskbar: 'Панель задач',
    clock: 'Часы',
    media: 'Музыка и Остров',
    system: 'Папки и Система'
  };

  // DOM
  const backdrop = document.getElementById('wdc-cc-backdrop');
  const winEl = document.getElementById('wdc-cc-window');
  const breadcrumbText = document.getElementById('cc-breadcrumb-text');
  const searchInput = document.getElementById('cc-search-input');
  const navBtns = document.querySelectorAll('.wdc-cc-nav-btn[data-cc-page]');
  const pages = document.querySelectorAll('.wdc-cc-page');

  const btnClose = document.getElementById('cc-btn-close');
  const btnCloseSide = document.getElementById('cc-btn-close-side');

  const CODE_TO_VK = {
    ShiftRight: { vk: 0xA1, label: 'RShift' },
    ShiftLeft: { vk: 0xA0, label: 'LShift' },
    ControlRight: { vk: 0xA3, label: 'RCtrl' },
    ControlLeft: { vk: 0xA2, label: 'LCtrl' },
    AltRight: { vk: 0xA5, label: 'RAlt' },
    AltLeft: { vk: 0xA4, label: 'LAlt' },
    Backquote: { vk: 0xC0, label: '`' },
    Tab: { vk: 0x09, label: 'Tab' },
    CapsLock: { vk: 0x14, label: 'CapsLock' },
    Insert: { vk: 0x2D, label: 'Insert' },
    Home: { vk: 0x24, label: 'Home' },
    End: { vk: 0x23, label: 'End' },
    PageUp: { vk: 0x21, label: 'PgUp' },
    PageDown: { vk: 0x22, label: 'PgDn' },
    Delete: { vk: 0x2E, label: 'Del' },
    Pause: { vk: 0x13, label: 'Pause' },
    ScrollLock: { vk: 0x91, label: 'ScrLk' },
    Space: { vk: 0x20, label: 'Space' },
    Backspace: { vk: 0x08, label: 'Backspace' },
    Minus: { vk: 0xBD, label: '-' },
    Equal: { vk: 0xBB, label: '=' },
    BracketLeft: { vk: 0xDB, label: '[' },
    BracketRight: { vk: 0xDD, label: ']' },
    Backslash: { vk: 0xDC, label: '\\' },
    Semicolon: { vk: 0xBA, label: ';' },
    Quote: { vk: 0xDE, label: "'" },
    Comma: { vk: 0xBC, label: ',' },
    Period: { vk: 0xBE, label: '.' },
    Slash: { vk: 0xBF, label: '/' },
    NumpadMultiply: { vk: 0x6A, label: 'Num*' },
    NumpadAdd: { vk: 0x6B, label: 'Num+' },
    NumpadSubtract: { vk: 0x6D, label: 'Num-' },
    NumpadDecimal: { vk: 0x6E, label: 'Num.' },
    NumpadDivide: { vk: 0x6F, label: 'Num/' }
  };

  function resolveKeyEventToBind(e) {
    const code = e.code || '';
    if (CODE_TO_VK[code]) return CODE_TO_VK[code];
    if (/^F([1-9]|1[0-2])$/.test(code)) {
      const n = parseInt(code.slice(1), 10);
      return { vk: 0x70 + (n - 1), label: code };
    }
    if (/^Key[A-Z]$/.test(code)) {
      const ch = code.charAt(3);
      return { vk: ch.charCodeAt(0), label: ch };
    }
    if (/^Digit[0-9]$/.test(code)) {
      const d = code.charAt(5);
      return { vk: d.charCodeAt(0), label: d };
    }
    if (/^Numpad[0-9]$/.test(code)) {
      const n = parseInt(code.charAt(6), 10);
      return { vk: 0x60 + n, label: `Num${n}` };
    }
    if (e.keyCode && e.keyCode >= 1 && e.keyCode <= 254 && e.keyCode !== 27) {
      return { vk: e.keyCode, label: (e.key && e.key.length === 1) ? e.key.toUpperCase() : (code || `Key ${e.keyCode}`) };
    }
    return null;
  }

  function applyCcHotkey(vk, label, save = true) {
    const validVk = (Number.isInteger(vk) && vk >= 1 && vk <= 254 && vk !== 27) ? vk : 0xA1;
    const validLabel = (label && String(label).trim()) ? String(label).trim() : 'RShift';
    ccHotkeyVk = validVk;
    ccHotkeyLabel = validLabel;

    if (save) {
      try {
        localStorage.setItem('wdc_cc_hotkey_vk', String(validVk));
        localStorage.setItem('wdc_cc_hotkey_label', validLabel);
      } catch (_) {}
    }

    const btn = document.getElementById('cc-hotkey-btn');
    if (btn && !isCapturingHotkey) btn.textContent = validLabel;
    const kbd = document.getElementById('cc-sidebar-kbd');
    if (kbd) kbd.textContent = validLabel;
    const resetBtn = document.getElementById('cc-hotkey-reset');
    if (resetBtn) resetBtn.style.display = (validVk === 0xA1) ? 'none' : '';

    postToHost({ type: 'setControlCenterHotkey', vk: validVk });
  }

  function stopHotkeyCapture() {
    if (!isCapturingHotkey) return;
    isCapturingHotkey = false;
    const btn = document.getElementById('cc-hotkey-btn');
    if (btn) {
      btn.classList.remove('is-recording');
      btn.textContent = ccHotkeyLabel;
    }
    postToHost({ type: 'setControlCenterHotkeyCapture', capturing: false });
  }

  function applyExplorerStyle(pct, save = true) {
    const clamped = Math.max(0, Math.min(20, Math.round(Number(pct))));
    ccExplorerTransparency = isNaN(clamped) ? 0 : clamped;

    const slider = document.getElementById('cc-sys-explorer-transparency');
    if (slider) slider.value = String(ccExplorerTransparency);
    const valEl = document.getElementById('cc-sys-explorer-transparency-val');
    if (valEl) valEl.textContent = `${ccExplorerTransparency}%`;

    if (save) {
      try {
        localStorage.setItem('wdc_explorer_transparency', String(ccExplorerTransparency));
      } catch (_) {}
    }

    postToHost({
      type: 'setExplorerStyle',
      transparency: ccExplorerTransparency
    });
  }

  function applyWinterTheme(enabled, save = true) {
    ccWinterTheme = !!enabled;
    const chk = document.getElementById('cc-sys-winter-theme');
    if (chk) chk.checked = ccWinterTheme;
    if (save) {
      try { localStorage.setItem('wdc_winter_theme', ccWinterTheme ? '1' : '0'); } catch (_) {}
    }
    postToHost({ type: 'setWinterTheme', enabled: ccWinterTheme });
  }

  function applyCcSize(size) {
    const valid = ['minimal', 'medium', 'large'].includes(size) ? size : 'medium';
    ccSize = valid;
    if (winEl) {
      winEl.classList.remove('cc-size-minimal', 'cc-size-large');
      if (valid !== 'medium') {
        winEl.classList.add(`cc-size-${valid}`);
      }
    }
    try { localStorage.setItem('wdc_cc_size', valid); } catch (_) {}
    setSegActive('cc-ctrl-size', valid);
    if (isOpen) {
      requestAnimationFrame(() => centerControlCenterWindow());
      setTimeout(() => centerControlCenterWindow(), 260);
    }
  }

  function applyFontPreset(preset) {
    const valid = ['inter', 'combo', 'mono', 'rounded', 'pixel'].includes(preset) ? preset : 'inter';
    document.body.classList.remove('font-preset-combo', 'font-preset-mono', 'font-preset-rounded', 'font-preset-pixel');
    if (valid !== 'inter') {
      document.body.classList.add(`font-preset-${valid}`);
    }
    try { localStorage.setItem('wdc_font_preset', valid); } catch (_) {}

    const ctrl = document.getElementById('cc-ctrl-font');
    if (ctrl) {
      ctrl.querySelectorAll('.wdc-cc-seg-btn').forEach(b => b.classList.toggle('active', b.dataset.val === valid));
    }
    const desc = document.getElementById('cc-font-desc');
    if (desc) desc.textContent = FONT_DESCRIPTIONS[valid] || FONT_DESCRIPTIONS.inter;
  }

  const PAGE_ORDER = ['overview', 'taskbar', 'clock', 'media', 'system'];
  let currentPageId = 'overview';

  function switchPage(pageId) {
    const prevPageId = currentPageId;
    const isSamePage = (prevPageId === pageId);
    const prevIdx = PAGE_ORDER.indexOf(prevPageId);
    const nextIdx = PAGE_ORDER.indexOf(pageId);
    const dir = (prevIdx !== -1 && nextIdx !== -1 && nextIdx < prevIdx) ? -1 : 1;
    currentPageId = pageId;

    navBtns.forEach(b => b.classList.toggle('active', b.dataset.ccPage === pageId));

    const targetPage = document.getElementById(`cc-page-${pageId}`);
    pages.forEach(p => {
      const active = (p === targetPage);
      p.classList.toggle('active', active);
      if (!active && window.anime) {
        window.anime.remove(p);
        p.style.opacity = '';
        p.style.transform = '';
      }
    });

    const scrollArea = winEl ? winEl.querySelector('.wdc-cc-scroll') : null;
    if (scrollArea && !isSamePage) {
      scrollArea.scrollTop = 0;
    }

    if (breadcrumbText) {
      breadcrumbText.textContent = PAGE_TITLES[pageId] || 'Обзор';
      if (window.anime && !isSamePage) {
        window.anime.remove(breadcrumbText);
        window.anime({
          targets: breadcrumbText,
          opacity: [0.2, 1],
          translateY: [dir * 5, 0],
          duration: 190,
          easing: 'easeOutCubic'
        });
      }
    }

    if (targetPage && window.anime && !isSamePage) {
      const items = targetPage.querySelectorAll('.wdc-cc-hero-title, .wdc-cc-card');
      window.anime.remove(targetPage);
      if (items.length) window.anime.remove(items);

      window.anime({
        targets: targetPage,
        opacity: [0, 1],
        translateY: [dir * 12, 0],
        scale: [0.988, 1],
        duration: 240,
        easing: 'easeOutCubic',
        complete: () => {
          targetPage.style.transform = '';
        }
      });

      if (items.length) {
        window.anime({
          targets: items,
          opacity: [0, 1],
          translateY: [dir * 10, 0],
          duration: 280,
          delay: window.anime.stagger(26),
          easing: 'easeOutQuart',
          complete: () => {
            items.forEach(el => {
              el.style.transform = '';
              el.style.opacity = '';
            });
          }
        });
      }
    }
  }

  function setSegActive(containerId, val) {
    const el = document.getElementById(containerId);
    if (!el) return;
    el.querySelectorAll('.wdc-cc-seg-btn').forEach(b => {
      b.classList.toggle('active', String(b.dataset.val) === String(val));
    });
  }

  function setDotState(id, on) {
    const row = document.getElementById(`cc-dot-${id}`);
    const val = document.getElementById(`cc-dot-${id}-val`);
    if (row) row.classList.toggle('is-off', !on);
    if (val) val.textContent = on ? 'Вкл' : 'Выкл';
  }

  function syncAllControls() {
    // 1. Taskbar
    const setChk = (id, v) => { const e = document.getElementById(id); if (e) e.checked = !!v; };
    setChk('cc-ov-taskbar', taskbarVisible);
    setChk('cc-tb-visible', taskbarVisible);
    setChk('cc-tb-replace', taskbarCfg.replaceWindowsTaskbar !== false);
    setChk('cc-tb-autohide', !!taskbarCfg.autohide);
    setChk('cc-tb-start', taskbarCfg.showStart !== false);
    setChk('cc-tb-search', taskbarCfg.showSearch !== false);
    setChk('cc-tb-weather', taskbarCfg.showWeather !== false);
    setChk('cc-tb-battery', taskbarCfg.showBattery !== false);
    setChk('cc-tb-volume', taskbarCfg.showVolume !== false);
    setChk('cc-tb-clock', taskbarCfg.showClock !== false);
    setChk('cc-tb-desktop', taskbarCfg.showDesktopButton !== false);
    setSegActive('cc-tb-alignment', taskbarCfg.alignment || 'left');
    setSegActive('cc-tb-traypos', taskbarCfg.trayPosition || 'right');
    setSegActive('cc-tb-margin', taskbarCfg.bottomMargin !== undefined ? taskbarCfg.bottomMargin : 8);

    const ovTbSt = document.getElementById('cc-ov-taskbar-status');
    if (ovTbSt) ovTbSt.textContent = taskbarVisible ? 'Активен' : 'Скрыт';
    setDotState('taskbar', taskbarVisible);

    // 2. Clock
    const clk = window.WDC_ClockWidget ? window.WDC_ClockWidget.getState() : { visible: true, format24: true, showSeconds: true, showDate: true, lang: 'ru', theme: 'glass-dark', fontSize: 'standard' };
    setChk('cc-ov-clock', clk.visible);
    setChk('cc-clk-visible', clk.visible);
    setChk('cc-clk-seconds', clk.showSeconds);
    setChk('cc-clk-date', clk.showDate);
    setSegActive('cc-clk-format', clk.format24 ? '24' : '12');
    setSegActive('cc-clk-lang', clk.lang || 'ru');
    setSegActive('cc-clk-theme', clk.theme || 'glass-dark');
    setSegActive('cc-clk-size', clk.fontSize || 'standard');
    const ovClkSt = document.getElementById('cc-ov-clock-status');
    if (ovClkSt) ovClkSt.textContent = clk.visible ? 'Активен' : 'Скрыт';
    setDotState('clock', clk.visible);

    // 3. Island & Media Widget
    const isl = window.WDC_Island ? window.WDC_Island.getState() : { visible: true, mediaWidgetVisible: false, themeColor: '#007AFF' };
    setChk('cc-ov-island', isl.visible);
    setChk('cc-isl-visible', isl.visible);
    setChk('cc-ov-media', isl.mediaWidgetVisible);
    setChk('cc-isl-mediawidget', isl.mediaWidgetVisible);
    const ovIslSt = document.getElementById('cc-ov-island-status');
    if (ovIslSt) ovIslSt.textContent = isl.visible ? 'Активен' : 'Скрыт';
    const ovMwSt = document.getElementById('cc-ov-media-status');
    if (ovMwSt) ovMwSt.textContent = isl.mediaWidgetVisible ? 'Активен' : 'Скрыт';
    setDotState('island', isl.visible);
    setDotState('media', isl.mediaWidgetVisible);

    // 4. Folders
    const snapOn = window.WDC_Folders ? window.WDC_Folders.isSnapEnabled() : true;
    setChk('cc-sys-snapgrid', snapOn);
    setDotState('grid', snapOn);

    // 5. Accent swatches & GUI options
    setChk('cc-style-liquidglass', ccLiquidGlass);
    setChk('cc-style-jelly', ccJellyEnabled);
    setChk('cc-style-sounds', ccSoundsEnabled);
    setSegActive('cc-ctrl-size', ccSize);
    const activeColor = (isl.themeColor || '#007AFF').toLowerCase();
    document.querySelectorAll('#cc-global-colors .wdc-cc-swatch').forEach(s => {
      s.classList.toggle('active', (s.dataset.color || '').toLowerCase() === activeColor);
    });
  }

  function pushTaskbarConfig() {
    postToHost({ type: 'updateTaskbarFromGui', config: taskbarCfg });
    syncAllControls();
  }

  function openControlCenter() {
    if (isOpen || isAnimatingClose || !backdrop) return;
    isOpen = true;
    postToHost({ type: 'setControlCenterState', open: true });
    postToHost({ type: 'getTaskbarConfig' });
    syncAllControls();

    backdrop.style.display = 'flex';
    backdrop.style.opacity = '0';
    centerControlCenterWindow();
    if (window.anime && winEl) {
      window.anime.remove(backdrop);
      window.anime.remove(winEl);
      window.anime({
        targets: backdrop,
        opacity: [0, 1],
        duration: 180,
        easing: 'easeOutQuad'
      });
      window.anime({
        targets: winEl,
        opacity: [0, 1],
        scale: [0.93, 1],
        translateY: [14, 0],
        duration: 240,
        easing: 'easeOutCubic',
        complete: () => {
          if (ccJellyEnabled && ccJellyBody) {
            ccJellyBody.impulse(0.65, -0.55, 0, 0);
          }
        }
      });
    } else {
      backdrop.style.opacity = '1';
    }
  }

  function closeControlCenter() {
    if (!isOpen || isAnimatingClose || !backdrop) return;
    stopHotkeyCapture();
    isOpen = false;
    isAnimatingClose = true;

    const finishClose = () => {
      isAnimatingClose = false;
      backdrop.style.display = 'none';
      backdrop.style.opacity = '';
      if (winEl) {
        winEl.style.opacity = '';
        winEl.style.transform = '';
      }
      if (searchInput) {
        searchInput.value = '';
        filterSettings('');
      }
      postToHost({ type: 'setControlCenterState', open: false });
    };

    if (window.anime && winEl) {
      window.anime.remove(backdrop);
      window.anime.remove(winEl);
      window.anime({
        targets: backdrop,
        opacity: [1, 0],
        duration: 170,
        easing: 'easeInQuad'
      });
      window.anime({
        targets: winEl,
        opacity: [1, 0],
        scale: [1, 0.93],
        translateY: [0, 12],
        duration: 180,
        easing: 'easeInCubic',
        complete: finishClose
      });
    } else {
      finishClose();
    }
  }

  function toggleControlCenter() {
    if (isOpen) closeControlCenter();
    else openControlCenter();
  }

  function filterSettings(query) {
    const q = (query || '').trim().toLowerCase();
    if (!q) {
      document.querySelectorAll('.wdc-cc-card').forEach(c => { c.style.display = ''; });
      return;
    }
    // При поиске показываем все разделы и фильтруем карточки по тексту и data-search
    pages.forEach(p => p.classList.add('active'));
    document.querySelectorAll('.wdc-cc-card').forEach(card => {
      const hay = ((card.dataset.search || '') + ' ' + card.textContent).toLowerCase();
      card.style.display = hay.includes(q) ? '' : 'none';
    });
  }

  function initControlCenter() {
    if (!backdrop) return;

    // Восстанавливаем сохранённый шрифт и опции Liquid Glass / Jelly / Звук
    try {
      const savedFont = localStorage.getItem('wdc_font_preset') || 'combo';
      applyFontPreset(savedFont);
      const savedSize = localStorage.getItem('wdc_cc_size') || 'medium';
      applyCcSize(savedSize);
      const savedExpTransp = parseInt(localStorage.getItem('wdc_explorer_transparency') || '0', 10);
      applyExplorerStyle(savedExpTransp, false);
      const savedWinter = localStorage.getItem('wdc_winter_theme') === '1';
      applyWinterTheme(savedWinter, false);
      const savedHkVk = parseInt(localStorage.getItem('wdc_cc_hotkey_vk') || '161', 10);
      const savedHkLabel = localStorage.getItem('wdc_cc_hotkey_label') || 'RShift';
      applyCcHotkey(savedHkVk, savedHkLabel, false);
      ccLiquidGlass = localStorage.getItem('wdc_cc_liquid_glass') === '1';
      ccJellyEnabled = localStorage.getItem('wdc_cc_jelly') !== '0';
      ccSoundsEnabled = localStorage.getItem('wdc_cc_sounds') !== '0';
    } catch (_) {
      applyFontPreset('combo');
    }
    if (window.WDCJelly && winEl) {
      ccJellyBody = new window.WDCJelly.JellyBody(winEl, { stiffness: 210, damping: 12, maxStretch: 0.06, maxSkewX: 3, maxRotate: 1.5, maxLag: 6 });
    }
    applyCcVisualOptions();
    setupControlCenterDragging();

    // Навигация по вкладкам
    navBtns.forEach(btn => {
      btn.addEventListener('click', () => {
        if (searchInput && searchInput.value) {
          searchInput.value = '';
          filterSettings('');
        }
        switchPage(btn.dataset.ccPage);
      });
    });

    if (searchInput) {
      searchInput.addEventListener('input', (e) => {
        const val = e.target.value;
        if (!val.trim()) {
          filterSettings('');
          const activeNav = document.querySelector('.wdc-cc-nav-btn.active');
          switchPage(activeNav ? activeNav.dataset.ccPage : 'overview');
        } else {
          filterSettings(val);
        }
      });
    }

    if (btnClose) btnClose.addEventListener('click', closeControlCenter);
    if (btnCloseSide) btnCloseSide.addEventListener('click', closeControlCenter);
    backdrop.addEventListener('pointerdown', (e) => {
      if (e.target === backdrop) closeControlCenter();
    });

    window.addEventListener('keydown', (e) => {
      if (isCapturingHotkey) {
        e.preventDefault();
        e.stopPropagation();
        if (e.key === 'Escape' || e.code === 'Escape') {
          stopHotkeyCapture();
          playToggleSound(false);
          return;
        }
        const bound = resolveKeyEventToBind(e);
        if (bound) {
          isCapturingHotkey = false;
          const btn = document.getElementById('cc-hotkey-btn');
          if (btn) btn.classList.remove('is-recording');
          postToHost({ type: 'setControlCenterHotkeyCapture', capturing: false });
          applyCcHotkey(bound.vk, bound.label, true);
          playToggleSound(true);
          pulseCcJelly(false);
        }
        return;
      }
      if (e.key === 'Escape' && isOpen) {
        e.preventDefault();
        closeControlCenter();
      }
    }, true);

    const hotkeyBtn = document.getElementById('cc-hotkey-btn');
    if (hotkeyBtn) {
      hotkeyBtn.addEventListener('click', () => {
        if (isCapturingHotkey) {
          stopHotkeyCapture();
          return;
        }
        isCapturingHotkey = true;
        hotkeyBtn.classList.add('is-recording');
        hotkeyBtn.textContent = 'Нажмите клавишу...';
        postToHost({ type: 'setControlCenterHotkeyCapture', capturing: true });
        playToggleSound(true);
      });
    }
    const hotkeyReset = document.getElementById('cc-hotkey-reset');
    if (hotkeyReset) {
      hotkeyReset.addEventListener('click', () => {
        stopHotkeyCapture();
        applyCcHotkey(0xA1, 'RShift', true);
        playToggleSound(false);
        pulseCcJelly(false);
      });
    }

    // Быстрые точки модулей внизу сайдбара
    document.querySelectorAll('.wdc-cc-module-dot-row[data-quick-toggle]').forEach(btn => {
      btn.addEventListener('click', () => {
        const mod = btn.dataset.quickToggle;
        let newState = true;
        if (mod === 'taskbar') {
          taskbarVisible = !taskbarVisible;
          newState = taskbarVisible;
          postToHost({ type: 'setTaskbarVisibleFromGui', visible: taskbarVisible });
        } else if (mod === 'clock' && window.WDC_ClockWidget) {
          newState = !window.WDC_ClockWidget.getState().visible;
          window.WDC_ClockWidget.toggleVisibility();
        } else if (mod === 'island' && window.WDC_Island) {
          newState = !window.WDC_Island.getState().visible;
          window.WDC_Island.setVisible(newState);
        } else if (mod === 'media' && window.WDC_Island) {
          newState = !window.WDC_Island.getState().mediaWidgetVisible;
          window.WDC_Island.setMediaWidgetVisible(newState);
        } else if (mod === 'grid' && window.WDC_Folders) {
          newState = !window.WDC_Folders.isSnapEnabled();
          window.WDC_Folders.setSnapEnabled(newState);
        }
        playToggleSound(newState);
        pulseCcJelly(false);
        syncAllControls();
      });
    });

    // Вспомогательная привязка чекбоксов со звуком и желейным откликом
    const bindChk = (id, fn) => {
      const el = document.getElementById(id);
      if (el) el.addEventListener('change', () => {
        fn(el.checked);
        playToggleSound(el.checked);
        pulseCcJelly(false);
        syncAllControls();
      });
    };
    const bindSeg = (id, fn) => {
      const el = document.getElementById(id);
      if (!el) return;
      el.querySelectorAll('.wdc-cc-seg-btn').forEach(b => {
        b.addEventListener('click', () => {
          fn(b.dataset.val);
          playToggleSound(true);
          pulseCcJelly(false);
          syncAllControls();
        });
      });
    };

    // Опции самой GUI (Liquid Glass, Желейность, Звуки)
    bindChk('cc-style-liquidglass', (v) => { ccLiquidGlass = v; applyCcVisualOptions(); });
    bindChk('cc-style-jelly', (v) => { ccJellyEnabled = v; applyCcVisualOptions(); });
    const sndEl = document.getElementById('cc-style-sounds');
    if (sndEl) {
      sndEl.addEventListener('change', () => {
        ccSoundsEnabled = sndEl.checked;
        applyCcVisualOptions();
        if (ccSoundsEnabled) playToggleSound(true);
        pulseCcJelly(false);
      });
    }

    // Обзор + Taskbar
    const setTbVis = (v) => { taskbarVisible = v; postToHost({ type: 'setTaskbarVisibleFromGui', visible: v }); };
    bindChk('cc-ov-taskbar', setTbVis);
    bindChk('cc-tb-visible', setTbVis);
    bindChk('cc-tb-replace', (v) => { taskbarCfg.replaceWindowsTaskbar = v; pushTaskbarConfig(); });
    bindChk('cc-tb-autohide', (v) => { taskbarCfg.autohide = v; pushTaskbarConfig(); });
    bindChk('cc-tb-start', (v) => { taskbarCfg.showStart = v; pushTaskbarConfig(); });
    bindChk('cc-tb-search', (v) => { taskbarCfg.showSearch = v; pushTaskbarConfig(); });
    bindChk('cc-tb-weather', (v) => { taskbarCfg.showWeather = v; pushTaskbarConfig(); });
    bindChk('cc-tb-battery', (v) => { taskbarCfg.showBattery = v; pushTaskbarConfig(); });
    bindChk('cc-tb-volume', (v) => { taskbarCfg.showVolume = v; pushTaskbarConfig(); });
    bindChk('cc-tb-clock', (v) => { taskbarCfg.showClock = v; pushTaskbarConfig(); });
    bindChk('cc-tb-desktop', (v) => { taskbarCfg.showDesktopButton = v; pushTaskbarConfig(); });
    bindSeg('cc-tb-alignment', (v) => { taskbarCfg.alignment = v; pushTaskbarConfig(); });
    bindSeg('cc-tb-traypos', (v) => { taskbarCfg.trayPosition = v; pushTaskbarConfig(); });
    bindSeg('cc-tb-margin', (v) => { taskbarCfg.bottomMargin = parseInt(v, 10) || 0; pushTaskbarConfig(); });
    const btnTbAddApp = document.getElementById('cc-tb-add-app');
    if (btnTbAddApp) {
      btnTbAddApp.addEventListener('click', () => {
        playToggleSound(true);
        pulseCcJelly(false);
        postToHost({ type: 'browseAndPinTaskbarApp' });
      });
    }

    // Clock
    const setClkVis = (v) => { if (window.WDC_ClockWidget) window.WDC_ClockWidget.updateSettings({ visible: v }); };
    bindChk('cc-ov-clock', setClkVis);
    bindChk('cc-clk-visible', setClkVis);
    bindChk('cc-clk-seconds', (v) => { if (window.WDC_ClockWidget) window.WDC_ClockWidget.updateSettings({ showSeconds: v }); });
    bindChk('cc-clk-date', (v) => { if (window.WDC_ClockWidget) window.WDC_ClockWidget.updateSettings({ showDate: v }); });
    bindSeg('cc-clk-format', (v) => { if (window.WDC_ClockWidget) window.WDC_ClockWidget.updateSettings({ format24: v === '24' }); });
    bindSeg('cc-clk-lang', (v) => { if (window.WDC_ClockWidget) window.WDC_ClockWidget.updateSettings({ lang: v }); });
    bindSeg('cc-clk-theme', (v) => { if (window.WDC_ClockWidget) window.WDC_ClockWidget.updateSettings({ theme: v }); });
    bindSeg('cc-clk-size', (v) => { if (window.WDC_ClockWidget) window.WDC_ClockWidget.updateSettings({ fontSize: v }); });

    // Dynamic Island & Media Widget
    const setIslVis = (v) => { if (window.WDC_Island) window.WDC_Island.setVisible(v); };
    const setMwVis = (v) => { if (window.WDC_Island) window.WDC_Island.setMediaWidgetVisible(v); };
    bindChk('cc-ov-island', setIslVis);
    bindChk('cc-isl-visible', setIslVis);
    bindChk('cc-ov-media', setMwVis);
    bindChk('cc-isl-mediawidget', setMwVis);

    const btnResetIsl = document.getElementById('cc-isl-reset-pos');
    if (btnResetIsl) {
      btnResetIsl.addEventListener('click', () => {
        if (window.WDC_Island) window.WDC_Island.resetPosition();
      });
    }

    // Шрифт, размер и глобальный акцент
    bindSeg('cc-ctrl-size', (v) => applyCcSize(v));
    bindSeg('cc-ctrl-font', (v) => applyFontPreset(v));
    document.querySelectorAll('#cc-global-colors .wdc-cc-swatch').forEach(sw => {
      sw.addEventListener('click', () => {
        const col = sw.dataset.color;
        if (window.WDC_Island) window.WDC_Island.setThemeColor(col);
        taskbarCfg.accentColor = col;
        pushTaskbarConfig();
        syncAllControls();
      });
    });

    // Папки и Система
    bindChk('cc-sys-winter-theme', (v) => {
      applyWinterTheme(v, true);
    });
    const expTranspSlider = document.getElementById('cc-sys-explorer-transparency');
    if (expTranspSlider) {
      expTranspSlider.addEventListener('input', () => {
        applyExplorerStyle(expTranspSlider.value, true);
      });
    }
    bindChk('cc-sys-snapgrid', (v) => { if (window.WDC_Folders) window.WDC_Folders.setSnapEnabled(v); });
    const btnAlign = document.getElementById('cc-sys-align-folders');
    if (btnAlign) btnAlign.addEventListener('click', () => { if (window.WDC_Folders) window.WDC_Folders.alignAll(); });
    const btnCreateFolder = document.getElementById('cc-sys-create-folder');
    if (btnCreateFolder) {
      btnCreateFolder.addEventListener('click', () => {
        closeControlCenter();
        if (window.WDC_Folders) window.WDC_Folders.openCreateModal();
      });
    }
    const btnAutostart = document.getElementById('cc-sys-autostart');
    if (btnAutostart) {
      btnAutostart.addEventListener('click', () => {
        postToHost({ type: 'reinstallAutostart' });
        btnAutostart.textContent = 'Обновлено';
        setTimeout(() => { btnAutostart.textContent = 'Обновить автозапуск'; }, 1600);
      });
    }

    // WebMessage от C++ (Right Shift и синхронизация настроек таскбара)
    if (isWebView2) {
      window.chrome.webview.addEventListener('message', (event) => {
        const msg = event.data;
        if (!msg || !msg.type) return;
        if (msg.type === 'toggleControlCenter') {
          if (isOpen && document.activeElement === searchInput) return;
          toggleControlCenter();
        } else if (msg.type === 'taskbarConfigData') {
          if (typeof msg.visible === 'boolean') taskbarVisible = msg.visible;
          if (msg.config && typeof msg.config === 'object') {
            taskbarCfg = Object.assign(taskbarCfg, msg.config);
          }
          syncAllControls();
        }
      });
    }
  }

  window.WDC_ControlCenter = { open: openControlCenter, close: closeControlCenter, toggle: toggleControlCenter };

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', initControlCenter);
  } else {
    initControlCenter();
  }
})();
