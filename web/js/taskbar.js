/**
 * WDC (Windows Desktop Customizer) - Taskbar Frontend Logic
 * Author: Sade
 * Split-Islands Architecture (App Dock + Independent System Tray on the Right)
 * Intelli-Hide, Bottom-Right Settings Modal, Widget Toggles, anime.js animations
 */

(function () {
  'use strict';

  // Состояние панели задач
  let taskbarConfig = {
    replaceWindowsTaskbar: true,
    autohide: false,
    alignment: 'left',   // 'left' (Win 10 style) | 'center' (Win 11 style)
    trayPosition: 'right', // 'right' (отдельный остров в правом углу) | 'dock' (в доке)
    bottomMargin: 8,     // 0 | 8 | 14
    accentColor: '#007AFF',
    showStart: true,
    showSearch: true,
    showWeather: true,
    showBattery: true,
    showVolume: true,
    showClock: true,
    showDesktopButton: true,
    pinnedApps: []
  };

  let runningApps = [];
  let runningAppOrder = []; // Пользовательский порядок незакреплённых запущенных приложений (по hwnd)
  let suppressNextClickUntil = 0;
  let isTaskbarEnabled = true;
  let isDesktopActive = true;
  let isAutohideHidden = false;
  let isFullscreenCovered = false;
  let isDraggingPinned = false;
  let draggedPinId = null;
  let autohideTimeout = null;
  let isSettingsModalOpen = false;
  let isContextMenuOpen = false;
  let isTrayOverflowOpen = false;
  let isCalendarOpen = false;
  let isBluetoothOpen = false;
  let isHoveringTaskbar = false;
  let isPointerDownOnDock = false;
  let pendingAppsRender = false;
  let activeContextTarget = null; // { type: 'pinned'|'running'|'empty', ... }

  function isMouseOverTaskbar() {
    return isHoveringTaskbar || isSettingsModalOpen || isContextMenuOpen || isTrayOverflowOpen || isCalendarOpen || isBluetoothOpen || isDraggingPinned;
  }

  // DOM Элементы
  const taskbarTriggerZone = document.getElementById('taskbar-trigger-zone');
  const taskbarContainer = document.getElementById('taskbar-container');
  const taskbarTrayContainer = document.getElementById('taskbar-tray-container');

  const startBtn = document.getElementById('taskbar-start-btn');
  const searchBtn = document.getElementById('taskbar-search-btn');
  const dividerStartApps = document.getElementById('divider-start-apps');
  const pinnedAppsList = document.getElementById('pinned-apps-list');
  const appsDynamicDivider = document.getElementById('apps-dynamic-divider');
  const runningAppsList = document.getElementById('running-apps-list');

  // Трей элементы
  const trayOverflowBtn = document.getElementById('tray-overflow-btn');
  const weatherItemEl = document.getElementById('tray-weather');
  const batteryItemEl = document.getElementById('tray-battery');
  const batteryTextEl = document.getElementById('battery-text');
  const batteryLevelBar = document.getElementById('battery-level-bar');
  const volumeItemEl = document.getElementById('tray-volume');
  const volumeTextEl = document.getElementById('volume-text');
  const clockItemEl = document.getElementById('tray-clock');
  const clockTimeEl = document.getElementById('clock-time');
  const clockDateEl = document.getElementById('clock-date');
  const settingsBtn = document.getElementById('tray-settings-btn');
  const showDesktopBtn = document.getElementById('btn-show-desktop');

  // Тултип, скрытый трей и контекстное меню
  const taskbarTooltip = document.getElementById('taskbar-tooltip');
  const trayOverflowPopup = document.getElementById('tray-overflow-popup');
  const trayOverflowGrid = document.getElementById('tray-overflow-grid');
  const trayCalendarPopup = document.getElementById('tray-calendar-popup');
  const calLiveTimeEl = document.getElementById('cal-live-time');
  const calLiveDateEl = document.getElementById('cal-live-date');
  const calMonthLabelEl = document.getElementById('cal-month-label');
  const calGridEl = document.getElementById('cal-grid');
  const calFooterEl = document.getElementById('cal-footer');
  const calBtnPrev = document.getElementById('cal-btn-prev');
  const calBtnNext = document.getElementById('cal-btn-next');
  const calBtnToday = document.getElementById('cal-btn-today');
  const trayBluetoothBtn = document.getElementById('tray-bluetooth');
  const trayBluetoothDot = document.getElementById('tray-bluetooth-dot');
  const trayBluetoothPopup = document.getElementById('tray-bluetooth-popup');
  const btSubtitleEl = document.getElementById('bt-subtitle');
  const btDevicesListEl = document.getElementById('bt-devices-list');
  const btBtnRefresh = document.getElementById('bt-btn-refresh');
  const btBtnSettings = document.getElementById('bt-btn-settings');
  const taskbarContextMenu = document.getElementById('taskbar-context-menu');
  const ctxMenuTitle = document.getElementById('ctx-menu-title');
  const ctxActionOpen = document.getElementById('ctx-action-open');
  const ctxActionMinimize = document.getElementById('ctx-action-minimize');
  const ctxActionClose = document.getElementById('ctx-action-close');
  const ctxDivApp = document.getElementById('ctx-div-app');
  const ctxActionNativeTray = document.getElementById('ctx-action-native-tray');
  const ctxActionPin = document.getElementById('ctx-action-pin');
  const ctxPinLabel = document.getElementById('ctx-pin-label');
  const ctxActionAdmin = document.getElementById('ctx-action-admin');
  const ctxActionExplorer = document.getElementById('ctx-action-explorer');
  const ctxActionTaskmgr = document.getElementById('ctx-action-taskmgr');
  const ctxActionToggleWin = document.getElementById('ctx-action-toggle-win');
  const ctxWinTbLabel = document.getElementById('ctx-win-tb-label');
  const ctxActionTaskbarSettings = document.getElementById('ctx-action-taskbar-settings');

  // Модальное окно настроек
  const settingsModal = document.getElementById('taskbar-settings-modal');
  const modalCloseBtn = document.getElementById('modal-close-btn');
  const ctrlAlignment = document.getElementById('ctrl-alignment');
  const ctrlTrayPos = document.getElementById('ctrl-tray-pos');
  const ctrlMargin = document.getElementById('ctrl-margin');
  const toggleAutohide = document.getElementById('toggle-autohide');
  const toggleReplaceWin = document.getElementById('toggle-replace-win');
  const toggleShowStart = document.getElementById('toggle-show-start');
  const toggleShowSearch = document.getElementById('toggle-show-search');
  const toggleShowWeather = document.getElementById('toggle-show-weather');
  const toggleShowBattery = document.getElementById('toggle-show-battery');
  const toggleShowVolume = document.getElementById('toggle-show-volume');
  const toggleShowClock = document.getElementById('toggle-show-clock');
  const toggleShowDesktop = document.getElementById('toggle-show-desktop');
  const colorPalette = document.getElementById('color-palette');

  const isWebView2 = window.chrome && window.chrome.webview;

  function postToHost(msg) {
    if (isWebView2) {
      window.chrome.webview.postMessage(msg);
    } else {
      console.log('[WebMessage -> C++ (Taskbar)]:', msg);
    }
  }

  // =========================================================================
  // Отправка зон перехвата мыши (Hit Rectangles) в C++
  // =========================================================================
  function updateDockHitRect() {
    if (!taskbarContainer) return;
    const rect = taskbarContainer.getBoundingClientRect();
    if (rect.width <= 0 || rect.height <= 0) return;
    const dpr = window.devicePixelRatio || 1;
    const pad = 8;
    postToHost({
      type: 'setTaskbarHitRect',
      rect: {
        x: Math.round((rect.left - pad) * dpr),
        y: Math.round((rect.top - pad) * dpr),
        width: Math.round((rect.width + pad * 2) * dpr),
        height: Math.round((rect.height + pad * 2) * dpr)
      }
    });
  }

  function updateTrayHitRect() {
    if (!taskbarTrayContainer) return;
    const rect = taskbarTrayContainer.getBoundingClientRect();
    if (rect.width <= 0 || rect.height <= 0) return;
    const dpr = window.devicePixelRatio || 1;
    const pad = 8;
    postToHost({
      type: 'setTrayHitRect',
      rect: {
        x: Math.round((rect.left - pad) * dpr),
        y: Math.round((rect.top - pad) * dpr),
        width: Math.round((rect.width + pad * 2) * dpr),
        height: Math.round((rect.height + pad * 2) * dpr)
      }
    });
  }

  function updateModalHitRect(isOpen) {
    if (!isOpen || !settingsModal) {
      postToHost({ type: 'setModalRect', isOpen: false });
      return;
    }
    const rect = settingsModal.getBoundingClientRect();
    const dpr = window.devicePixelRatio || 1;
    postToHost({
      type: 'setModalRect',
      isOpen: true,
      rect: {
        x: Math.round(rect.left * dpr),
        y: Math.round(rect.top * dpr),
        width: Math.round(rect.width * dpr),
        height: Math.round(rect.height * dpr)
      }
    });
  }

  function updateMenuHitRect(isOpen) {
    if (!isOpen || !taskbarContextMenu) {
      postToHost({ type: 'setMenuRect', isOpen: false });
      return;
    }
    const rect = taskbarContextMenu.getBoundingClientRect();
    const dpr = window.devicePixelRatio || 1;
    postToHost({
      type: 'setMenuRect',
      isOpen: true,
      rect: {
        x: Math.round(rect.left * dpr),
        y: Math.round(rect.top * dpr),
        width: Math.round(rect.width * dpr),
        height: Math.round(rect.height * dpr)
      }
    });
  }

  function updateAllHitRects() {
    updateDockHitRect();
    updateTrayHitRect();
    if (isSettingsModalOpen) updateModalHitRect(true);
    if (isContextMenuOpen) updateMenuHitRect(true);
    else if (isCalendarOpen) updateCalendarHitRect(true);
    else if (isBluetoothOpen) updateBluetoothHitRect(true);
    else if (isTrayOverflowOpen) updateTrayOverflowHitRect(true);
  }

  // =========================================================================
  // Стеклянное окно Bluetooth-устройств
  // =========================================================================
  let btPendingAddrs = new Set();

  function getBtDeviceIconSvg(category) {
    switch (category) {
      case 'audio':
        return '<svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M3 18v-6a9 9 0 0 1 18 0v6"></path><path d="M21 19a2 2 0 0 1-2 2h-1a2 2 0 0 1-2-2v-3a2 2 0 0 1 2-2h3zM3 19a2 2 0 0 0 2 2h1a2 2 0 0 0 2-2v-3a2 2 0 0 0-2-2H3z"></path></svg>';
      case 'mouse':
        return '<svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="6" y="3" width="12" height="18" rx="6"></rect><line x1="12" y1="7" x2="12" y2="11"></line></svg>';
      case 'keyboard':
        return '<svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="2" y="6" width="20" height="12" rx="2"></rect><line x1="6" y1="10" x2="6" y2="10"></line><line x1="10" y1="10" x2="10" y2="10"></line><line x1="14" y1="10" x2="14" y2="10"></line><line x1="18" y1="10" x2="18" y2="10"></line><line x1="7" y1="14" x2="17" y2="14"></line></svg>';
      case 'gamepad':
        return '<svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><line x1="6" y1="12" x2="10" y2="12"></line><line x1="8" y1="10" x2="8" y2="14"></line><line x1="15" y1="13" x2="15.01" y2="13"></line><line x1="18" y1="11" x2="18.01" y2="11"></line><rect x="2" y="6" width="20" height="12" rx="4"></rect></svg>';
      case 'phone':
        return '<svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><rect x="7" y="2" width="10" height="20" rx="2"></rect><line x1="12" y1="18" x2="12.01" y2="18"></line></svg>';
      default:
        return '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><polyline points="6.5 6.5 17.5 17.5 12 23 12 1 17.5 6.5 6.5 17.5"></polyline></svg>';
    }
  }

  function updateBluetoothHitRect(isOpen) {
    if (!isOpen || !trayBluetoothPopup) {
      if (!isContextMenuOpen && !isTrayOverflowOpen && !isCalendarOpen) {
        postToHost({ type: 'setMenuRect', isOpen: false });
      }
      return;
    }
    const rect = trayBluetoothPopup.getBoundingClientRect();
    const dpr = window.devicePixelRatio || 1;
    postToHost({
      type: 'setMenuRect',
      isOpen: true,
      rect: {
        x: Math.round((rect.left - 6) * dpr),
        y: Math.round((rect.top - 6) * dpr),
        width: Math.round((rect.width + 12) * dpr),
        height: Math.round((rect.height + 12) * dpr)
      }
    });
  }

  function renderBluetoothDevices(data) {
    const devices = Array.isArray(data && data.devices) ? data.devices : [];
    const available = data ? (data.available !== false) : true;
    const radioOn = data ? (data.radioOn !== false) : true;
    if (data && data.actionAddress) {
      btPendingAddrs.delete(data.actionAddress);
    }

    const connectedDevs = devices.filter(d => d.connected);
    if (trayBluetoothBtn) {
      trayBluetoothBtn.classList.toggle('has-connected', connectedDevs.length > 0);
      trayBluetoothBtn.style.opacity = (!available || !radioOn) ? '0.45' : '';
      if (!available) {
        trayBluetoothBtn.dataset.btTip = 'Bluetooth адаптер не найден';
      } else if (!radioOn) {
        trayBluetoothBtn.dataset.btTip = 'Bluetooth выключен';
      } else if (connectedDevs.length > 0) {
        trayBluetoothBtn.dataset.btTip = 'Bluetooth: ' + connectedDevs.map(d => d.name).join(', ');
      } else {
        trayBluetoothBtn.dataset.btTip = 'Bluetooth: нет подключённых устройств';
      }
    }
    if (trayBluetoothDot) {
      trayBluetoothDot.style.display = connectedDevs.length > 0 ? 'block' : 'none';
    }

    if (btSubtitleEl) {
      if (!available) btSubtitleEl.textContent = 'Адаптер не найден';
      else if (!radioOn) btSubtitleEl.textContent = 'Bluetooth выключен';
      else if (connectedDevs.length > 0) btSubtitleEl.textContent = `Подключено: ${connectedDevs.length}`;
      else btSubtitleEl.textContent = devices.length > 0 ? `Сопряжено устройств: ${devices.length}` : 'Нет сопряжённых устройств';
    }

    if (!btDevicesListEl) return;
    btDevicesListEl.innerHTML = '';

    if (!available) {
      btDevicesListEl.innerHTML = '<div class="bt-empty">Bluetooth-адаптер на этом ПК не обнаружен</div>';
      if (isBluetoothOpen) requestAnimationFrame(() => updateBluetoothHitRect(true));
      return;
    }

    if (devices.length === 0) {
      btDevicesListEl.innerHTML = '<div class="bt-empty">Нет подключённых или ранее сопряжённых устройств</div>';
      if (isBluetoothOpen) requestAnimationFrame(() => updateBluetoothHitRect(true));
      return;
    }

    devices.forEach(dev => {
      const row = document.createElement('div');
      row.className = 'bt-device-row' + (dev.connected ? ' is-connected' : '');

      const left = document.createElement('div');
      left.className = 'bt-dev-left';

      const iconWrap = document.createElement('div');
      iconWrap.className = 'bt-dev-icon';
      iconWrap.innerHTML = getBtDeviceIconSvg(dev.category);
      left.appendChild(iconWrap);

      const meta = document.createElement('div');
      meta.className = 'bt-dev-meta';

      const nameEl = document.createElement('div');
      nameEl.className = 'bt-dev-name';
      nameEl.textContent = dev.name || dev.address;
      meta.appendChild(nameEl);

      const statusEl = document.createElement('div');
      statusEl.className = 'bt-dev-status';
      statusEl.textContent = dev.connected ? 'Подключено' : 'Сопряжено (отключено)';
      meta.appendChild(statusEl);

      left.appendChild(meta);
      row.appendChild(left);

      const btn = document.createElement('button');
      btn.className = 'bt-action-btn';
      const isPending = btPendingAddrs.has(dev.address);
      btn.disabled = isPending;
      btn.textContent = isPending ? '...' : (dev.connected ? 'Отключить' : 'Подключить');

      btn.addEventListener('click', (e) => {
        e.stopPropagation();
        if (btPendingAddrs.has(dev.address)) return;
        btPendingAddrs.add(dev.address);
        btn.disabled = true;
        btn.textContent = '...';
        postToHost({
          type: dev.connected ? 'disconnectBluetoothDevice' : 'connectBluetoothDevice',
          address: dev.address
        });
      });

      row.appendChild(btn);
      btDevicesListEl.appendChild(row);
    });

    if (isBluetoothOpen) {
      requestAnimationFrame(() => updateBluetoothHitRect(true));
    }
  }

  function openBluetoothPopup() {
    if (!trayBluetoothPopup) return;
    if (isContextMenuOpen) closeContextMenu();
    if (isSettingsModalOpen) closeSettingsModal();
    if (isTrayOverflowOpen) closeTrayOverflowPopup();
    if (isCalendarOpen) closeCalendarPopup();

    isBluetoothOpen = true;
    showTaskbar();
    postToHost({ type: 'setTaskbarExpanded', expanded: true });
    trayBluetoothPopup.style.display = 'block';
    if (btDevicesListEl && btDevicesListEl.children.length === 0) {
      btDevicesListEl.innerHTML = '<div class="bt-empty">Загрузка устройств...</div>';
    }

    if (window.anime) {
      window.anime.remove(trayBluetoothPopup);
      window.anime({
        targets: trayBluetoothPopup,
        opacity: [0, 1],
        translateY: [14, 0],
        scale: [0.94, 1],
        duration: 240,
        easing: 'easeOutCubic',
        complete: () => updateBluetoothHitRect(true)
      });
    } else {
      updateBluetoothHitRect(true);
    }
    setTimeout(() => updateBluetoothHitRect(true), 60);
    postToHost({ type: 'getBluetoothDevices' });
  }

  function closeBluetoothPopup() {
    if (!isBluetoothOpen) return;
    isBluetoothOpen = false;
    if (trayBluetoothPopup) trayBluetoothPopup.style.display = 'none';
    updateBluetoothHitRect(false);
    if (!isContextMenuOpen && !isSettingsModalOpen && !isTrayOverflowOpen && !isCalendarOpen) {
      postToHost({ type: 'setTaskbarExpanded', expanded: false });
    }
    setTimeout(updateAllHitRects, 60);
    if ((taskbarConfig.autohide || isFullscreenCovered) && !isDesktopActive) {
      scheduleAutohide(350);
    }
  }

  // =========================================================================
  // Стеклянный календарь с числами и датами (клик по часам в трее)
  // =========================================================================
  const CAL_MONTHS_NOM = ['Январь', 'Февраль', 'Март', 'Апрель', 'Май', 'Июнь', 'Июль', 'Август', 'Сентябрь', 'Октябрь', 'Ноябрь', 'Декабрь'];
  const CAL_MONTHS_GEN = ['января', 'февраля', 'марта', 'апреля', 'мая', 'июня', 'июля', 'августа', 'сентября', 'октября', 'ноября', 'декабря'];
  const CAL_DAYS_FULL = ['Воскресенье', 'Понедельник', 'Вторник', 'Среда', 'Четверг', 'Пятница', 'Суббота'];
  let calViewYear = new Date().getFullYear();
  let calViewMonth = new Date().getMonth();
  let calSelectedDate = new Date();

  function updateCalendarHitRect(isOpen) {
    if (!isOpen || !trayCalendarPopup) {
      if (!isContextMenuOpen && !isTrayOverflowOpen) {
        postToHost({ type: 'setMenuRect', isOpen: false });
      }
      return;
    }
    const rect = trayCalendarPopup.getBoundingClientRect();
    const dpr = window.devicePixelRatio || 1;
    postToHost({
      type: 'setMenuRect',
      isOpen: true,
      rect: {
        x: Math.round((rect.left - 6) * dpr),
        y: Math.round((rect.top - 6) * dpr),
        width: Math.round((rect.width + 12) * dpr),
        height: Math.round((rect.height + 12) * dpr)
      }
    });
  }

  function updateCalendarFooter(dateObj) {
    if (!calFooterEl || !dateObj) return;
    const now = new Date();
    const todayMid = new Date(now.getFullYear(), now.getMonth(), now.getDate());
    const selMid = new Date(dateObj.getFullYear(), dateObj.getMonth(), dateObj.getDate());
    const diffDays = Math.round((selMid - todayMid) / 86400000);
    let rel = 'сегодня';
    if (diffDays === 1) rel = 'завтра';
    else if (diffDays === -1) rel = 'вчера';
    else if (diffDays > 1) rel = `через ${diffDays} дн.`;
    else if (diffDays < -1) rel = `${Math.abs(diffDays)} дн. назад`;

    const dayName = CAL_DAYS_FULL[dateObj.getDay()];
    const mGen = CAL_MONTHS_GEN[dateObj.getMonth()];
    calFooterEl.textContent = `${dayName}, ${dateObj.getDate()} ${mGen} ${dateObj.getFullYear()} • ${rel}`;
  }

  function renderCalendarGrid() {
    if (!calGridEl || !calMonthLabelEl) return;
    calMonthLabelEl.textContent = `${CAL_MONTHS_NOM[calViewMonth]} ${calViewYear}`;
    calGridEl.innerHTML = '';

    const now = new Date();
    const todayY = now.getFullYear(), todayM = now.getMonth(), todayD = now.getDate();
    const selY = calSelectedDate.getFullYear(), selM = calSelectedDate.getMonth(), selD = calSelectedDate.getDate();

    const firstDay = new Date(calViewYear, calViewMonth, 1);
    const startOffset = (firstDay.getDay() + 6) % 7; // Пн = 0 .. Вс = 6
    const daysInMonth = new Date(calViewYear, calViewMonth + 1, 0).getDate();
    const prevMonthDays = new Date(calViewYear, calViewMonth, 0).getDate();

    for (let i = 0; i < 42; i++) {
      const cell = document.createElement('div');
      cell.className = 'cal-day';
      let y = calViewYear, m = calViewMonth, d = 1;
      let isOther = false;

      if (i < startOffset) {
        isOther = true;
        d = prevMonthDays - startOffset + i + 1;
        m = calViewMonth - 1;
        if (m < 0) { m = 11; y--; }
      } else if (i >= startOffset + daysInMonth) {
        isOther = true;
        d = i - (startOffset + daysInMonth) + 1;
        m = calViewMonth + 1;
        if (m > 11) { m = 0; y++; }
      } else {
        d = i - startOffset + 1;
      }

      cell.textContent = String(d);
      if (isOther) cell.classList.add('is-other-month');
      const col = i % 7;
      if (col === 5 || col === 6) cell.classList.add('is-weekend');
      if (y === todayY && m === todayM && d === todayD) cell.classList.add('is-today');
      if (y === selY && m === selM && d === selD) cell.classList.add('is-selected');

      cell.addEventListener('click', (e) => {
        e.stopPropagation();
        calSelectedDate = new Date(y, m, d);
        if (isOther) {
          calViewYear = y;
          calViewMonth = m;
        }
        renderCalendarGrid();
        updateCalendarFooter(calSelectedDate);
      });

      calGridEl.appendChild(cell);
    }

    updateCalendarFooter(calSelectedDate);
  }

  function openCalendarPopup() {
    if (!trayCalendarPopup) return;
    if (isContextMenuOpen) closeContextMenu();
    if (isSettingsModalOpen) closeSettingsModal();
    if (isTrayOverflowOpen) closeTrayOverflowPopup();
    if (isBluetoothOpen) closeBluetoothPopup();

    isCalendarOpen = true;
    const now = new Date();
    calViewYear = now.getFullYear();
    calViewMonth = now.getMonth();
    calSelectedDate = now;
    renderCalendarGrid();
    updateClock();

    showTaskbar();
    postToHost({ type: 'setTaskbarExpanded', expanded: true });
    trayCalendarPopup.style.display = 'block';

    if (window.anime) {
      window.anime.remove(trayCalendarPopup);
      window.anime({
        targets: trayCalendarPopup,
        opacity: [0, 1],
        translateY: [14, 0],
        scale: [0.94, 1],
        duration: 240,
        easing: 'easeOutCubic',
        complete: () => updateCalendarHitRect(true)
      });
    } else {
      updateCalendarHitRect(true);
    }
    setTimeout(() => updateCalendarHitRect(true), 60);
  }

  function closeCalendarPopup() {
    if (!isCalendarOpen) return;
    isCalendarOpen = false;
    if (trayCalendarPopup) trayCalendarPopup.style.display = 'none';
    updateCalendarHitRect(false);
    if (!isContextMenuOpen && !isSettingsModalOpen && !isTrayOverflowOpen) {
      postToHost({ type: 'setTaskbarExpanded', expanded: false });
    }
    setTimeout(updateAllHitRects, 60);
    if ((taskbarConfig.autohide || isFullscreenCovered) && !isDesktopActive) {
      scheduleAutohide(350);
    }
  }

  function updateTrayOverflowHitRect(isOpen) {
    if (!isOpen || !trayOverflowPopup) {
      if (!isContextMenuOpen) {
        postToHost({ type: 'setMenuRect', isOpen: false });
      }
      return;
    }
    const rect = trayOverflowPopup.getBoundingClientRect();
    const dpr = window.devicePixelRatio || 1;
    postToHost({
      type: 'setMenuRect',
      isOpen: true,
      rect: {
        x: Math.round((rect.left - 6) * dpr),
        y: Math.round((rect.top - 6) * dpr),
        width: Math.round((rect.width + 12) * dpr),
        height: Math.round((rect.height + 12) * dpr)
      }
    });
  }

  function openTrayOverflowPopup() {
    if (!trayOverflowPopup) return;
    if (isContextMenuOpen) closeContextMenu();
    if (isSettingsModalOpen) closeSettingsModal();
    if (isCalendarOpen) closeCalendarPopup();
    if (isBluetoothOpen) closeBluetoothPopup();

    isTrayOverflowOpen = true;
    if (trayOverflowBtn) trayOverflowBtn.classList.add('active');
    showTaskbar();
    postToHost({ type: 'setTaskbarExpanded', expanded: true });

    trayOverflowPopup.style.display = 'block';
    if (trayOverflowGrid && trayOverflowGrid.children.length === 0) {
      trayOverflowGrid.innerHTML = '<div class="tray-overflow-empty">Загрузка...</div>';
    }

    if (window.anime) {
      window.anime.remove(trayOverflowPopup);
      window.anime({
        targets: trayOverflowPopup,
        opacity: [0, 1],
        translateY: [12, 0],
        scale: [0.94, 1],
        duration: 240,
        easing: 'easeOutCubic',
        complete: () => updateTrayOverflowHitRect(true)
      });
    } else {
      updateTrayOverflowHitRect(true);
    }
    setTimeout(() => updateTrayOverflowHitRect(true), 60);
    postToHost({ type: 'getHiddenTrayApps' });
  }

  function closeTrayOverflowPopup() {
    if (!isTrayOverflowOpen) return;
    isTrayOverflowOpen = false;
    if (trayOverflowBtn) trayOverflowBtn.classList.remove('active');
    hideTooltip();
    if (trayOverflowPopup) trayOverflowPopup.style.display = 'none';
    updateTrayOverflowHitRect(false);
    if (!isContextMenuOpen && !isSettingsModalOpen) {
      postToHost({ type: 'setTaskbarExpanded', expanded: false });
    }
    setTimeout(updateAllHitRects, 60);
    if ((taskbarConfig.autohide || isFullscreenCovered) && !isDesktopActive) {
      scheduleAutohide(350);
    }
  }

  function renderHiddenTrayApps(apps) {
    if (!trayOverflowGrid) return;
    trayOverflowGrid.innerHTML = '';

    if (!apps || apps.length === 0) {
      trayOverflowGrid.innerHTML = '<div class="tray-overflow-empty">Нет скрытых приложений</div>';
      updateTrayOverflowHitRect(true);
      return;
    }

    const cols = Math.min(5, Math.max(1, apps.length));
    trayOverflowGrid.style.gridTemplateColumns = `repeat(${cols}, 44px)`;

    apps.forEach(app => {
      const tile = document.createElement('div');
      tile.className = 'tray-overflow-app';

      const img = document.createElement('img');
      img.src = app.icon || 'assets/icons/app-default.svg';
      img.alt = app.name || 'App';
      tile.appendChild(img);

      tile.addEventListener('mouseenter', () => showTooltip(tile, app.name));
      tile.addEventListener('mouseleave', hideTooltip);

      tile.addEventListener('click', (e) => {
        e.stopPropagation();
        animateBounce(tile);
        postToHost({ type: 'activateTrayApp', pid: app.pid, exePath: app.exePath });
        closeTrayOverflowPopup();
      });

      tile.addEventListener('contextmenu', (e) => {
        e.preventDefault();
        e.stopPropagation();
        closeTrayOverflowPopup();
        openContextMenu(e, { type: 'trayApp', trayApp: app });
      });

      trayOverflowGrid.appendChild(tile);
    });

    if (isTrayOverflowOpen) {
      requestAnimationFrame(() => updateTrayOverflowHitRect(true));
    }
  }

  // =========================================================================
  // Применение конфигурации к интерфейсу (Live Update)
  // =========================================================================
  function applyTaskbarConfig() {
    // Сбрасываем инлайн-transform от анимаций, чтобы CSS-центрирование (translateX(-50%)) работало точно
    taskbarContainer.style.transform = '';
    taskbarTrayContainer.style.transform = '';

    // 1. Выравнивание приложений (По центру / Слева)
    if (taskbarConfig.alignment === 'left') {
      taskbarContainer.classList.add('align-left');
    } else {
      taskbarContainer.classList.remove('align-left');
    }

    // 2. Позиция острова функций (Справа / В доке)
    if (taskbarConfig.trayPosition === 'dock') {
      taskbarTrayContainer.classList.add('in-dock');
    } else {
      taskbarTrayContainer.classList.remove('in-dock');
    }

    // 3. Отступ от края экрана
    const margin = (taskbarConfig.bottomMargin !== undefined) ? taskbarConfig.bottomMargin : 8;
    document.documentElement.style.setProperty('--bottom-margin', `${margin}px`);

    // 4. Акцентный цвет
    if (taskbarConfig.accentColor) {
      document.documentElement.style.setProperty('--accent-color', taskbarConfig.accentColor);
      const hex = taskbarConfig.accentColor.replace('#', '');
      const r = parseInt(hex.substring(0, 2), 16) || 0;
      const g = parseInt(hex.substring(2, 4), 16) || 122;
      const b = parseInt(hex.substring(4, 6), 16) || 255;
      const lum = (0.299 * r + 0.587 * g + 0.114 * b) / 255;
      document.documentElement.style.setProperty('--accent-on-color', lum > 0.62 ? '#11141c' : '#ffffff');
      document.documentElement.style.setProperty('--accent-glow', `rgba(${r}, ${g}, ${b}, 0.45)`);
    }

    // 5. Видимость элементов
    startBtn.style.display = taskbarConfig.showStart !== false ? 'flex' : 'none';
    searchBtn.style.display = taskbarConfig.showSearch !== false ? 'flex' : 'none';
    weatherItemEl.style.display = taskbarConfig.showWeather !== false ? 'flex' : 'none';
    batteryItemEl.style.display = taskbarConfig.showBattery !== false ? 'flex' : 'none';
    volumeItemEl.style.display = taskbarConfig.showVolume !== false ? 'flex' : 'none';
    clockItemEl.style.display = taskbarConfig.showClock !== false ? 'flex' : 'none';
    showDesktopBtn.style.display = taskbarConfig.showDesktopButton !== false ? 'flex' : 'none';

    if (taskbarConfig.showStart === false && taskbarConfig.showSearch === false) {
      dividerStartApps.style.display = 'none';
    } else {
      dividerStartApps.style.display = 'block';
    }

    syncModalUI();
    setTimeout(updateAllHitRects, 60);
  }

  function syncModalUI() {
    // Сегмент выравнивания
    ctrlAlignment.querySelectorAll('.seg-btn').forEach(btn => {
      btn.classList.toggle('active', btn.dataset.value === taskbarConfig.alignment);
    });

    // Сегмент позиции трея
    if (ctrlTrayPos) {
      ctrlTrayPos.querySelectorAll('.seg-btn').forEach(btn => {
        btn.classList.toggle('active', (btn.dataset.value === (taskbarConfig.trayPosition || 'right')));
      });
    }

    // Сегмент отступа
    ctrlMargin.querySelectorAll('.seg-btn').forEach(btn => {
      btn.classList.toggle('active', parseInt(btn.dataset.value) === taskbarConfig.bottomMargin);
    });

    // Чекбоксы поведения
    toggleAutohide.checked = !!taskbarConfig.autohide;
    toggleReplaceWin.checked = !!taskbarConfig.replaceWindowsTaskbar;
    ctxWinTbLabel.textContent = taskbarConfig.replaceWindowsTaskbar ? 'Вернуть стандартную панель задач' : 'Скрыть панель задач Windows';

    // Чекбоксы виджетов
    toggleShowStart.checked = taskbarConfig.showStart !== false;
    toggleShowSearch.checked = taskbarConfig.showSearch !== false;
    toggleShowWeather.checked = taskbarConfig.showWeather !== false;
    toggleShowBattery.checked = taskbarConfig.showBattery !== false;
    toggleShowVolume.checked = taskbarConfig.showVolume !== false;
    toggleShowClock.checked = taskbarConfig.showClock !== false;
    toggleShowDesktop.checked = taskbarConfig.showDesktopButton !== false;

    // Палитра цветов
    colorPalette.querySelectorAll('.color-circle').forEach(circle => {
      circle.classList.toggle('active', circle.dataset.color.toLowerCase() === (taskbarConfig.accentColor || '').toLowerCase());
    });
  }

  function saveConfig() {
    postToHost({
      type: 'saveTaskbarConfig',
      config: taskbarConfig
    });
  }

  // =========================================================================
  // Логика плавного автоскрытия (Intelli-Hide) с мгновенной синхронизацией кликов
  // =========================================================================
  function showTaskbar() {
    if (!isTaskbarEnabled) return;
    clearTimeout(autohideTimeout);
    if (isAutohideHidden) {
      isAutohideHidden = false;

      // 1. Мгновенно возвращаем окно C++ в рабочие координаты
      postToHost({
        type: 'setTaskbarVisibility',
        visible: true,
        animating: false
      });

      // 2. Убираем класс автоскрытия для CSS-анимации выезда
      taskbarContainer.classList.remove('autohide-hidden');
      taskbarTrayContainer.classList.remove('autohide-hidden');

      postToHost({
        type: 'setTaskbarState',
        isAutohideHidden: false
      });

      setTimeout(updateAllHitRects, 100);
    }
  }

  function hideTaskbar() {
    if (!isTaskbarEnabled) return;
    if (!taskbarConfig.autohide && !isFullscreenCovered) return;
    if (isDesktopActive && !isFullscreenCovered) return; // На рабочем столе панель остаётся видна
    if (isMouseOverTaskbar()) return; // Не скрывать пока курсор над панелью или открыты меню

    if (!isAutohideHidden) {
      isAutohideHidden = true;

      // 1. В САМОМ НАЧАЛЕ анимации отправляем visible = false (animating = true),
      // чтобы C++ мгновенно обнулил регион окна (SetWindowRgn -> 0x0).
      // Это полностью исключает любые ложные клики.
      postToHost({
        type: 'setTaskbarVisibility',
        visible: false,
        animating: true
      });

      // 2. Запускаем плавную анимацию скрытия
      taskbarContainer.classList.add('autohide-hidden');
      taskbarTrayContainer.classList.add('autohide-hidden');

      postToHost({
        type: 'setTaskbarState',
        isAutohideHidden: true
      });

      // 3. После завершения анимации сообщаем C++ скрыть окно
      setTimeout(() => {
        if (isAutohideHidden) {
          postToHost({
            type: 'setTaskbarVisibility',
            visible: false,
            animating: false
          });
        }
      }, 350);
    }
  }

  function scheduleAutohide(delay = 800) {
    if (!isTaskbarEnabled) return;
    clearTimeout(autohideTimeout);
    if ((!taskbarConfig.autohide && !isFullscreenCovered) || (isDesktopActive && !isFullscreenCovered) || isMouseOverTaskbar()) {
      return;
    }
    autohideTimeout = setTimeout(hideTaskbar, delay);
  }

  // Наведение на триггерную полосу у края экрана
  taskbarTriggerZone.addEventListener('mouseenter', () => {
    if (taskbarConfig.autohide || isFullscreenCovered) {
      showTaskbar();
    }
  });

  // Наведение на док или трей + живая желейная реакция на курсор
  [
    { el: taskbarContainer, getJelly: () => dockJelly },
    { el: taskbarTrayContainer, getJelly: () => trayJelly }
  ].forEach(({ el, getJelly }) => {
    let lastHoverX = null;
    let lastHoverTime = 0;

    el.addEventListener('mouseenter', (e) => {
      isHoveringTaskbar = true;
      clearTimeout(autohideTimeout);
      if (isAutohideHidden) {
        showTaskbar();
      }
      lastHoverX = e.clientX;
      lastHoverTime = performance.now();
      const jelly = getJelly();
      if (jelly && !el.classList.contains('autohide-hidden')) {
        jelly.impulse(0.55, -0.5, 0, 0);
      }
    });

    el.addEventListener('pointermove', (e) => {
      if (el.classList.contains('autohide-hidden')) return;
      const jelly = getJelly();
      if (!jelly) return;
      const now = performance.now();
      if (lastHoverX !== null) {
        const dt = Math.max(8, now - lastHoverTime) / 1000;
        const vx = (e.clientX - lastHoverX) / dt;
        // Мягкий магнитный желейный отклик дока на движение мыши по нему
        const clamped = Math.max(-1800, Math.min(1800, vx));
        const nx = Math.tanh(clamped / 1600);
        jelly.targetSx = Math.abs(nx) * 0.035;
        jelly.targetSy = -Math.abs(nx) * 0.025;
        jelly.targetSkx = -nx * 2.4;
        jelly.targetRot = nx * 0.65;
        jelly.targetLagX = nx * 4.5;
        jelly.isDragging = true;
        jelly.lastDragTime = now;
        jelly.smoothVx = clamped * 0.35;
        jelly.wake();
      }
      lastHoverX = e.clientX;
      lastHoverTime = now;
    });

    el.addEventListener('mouseleave', () => {
      isHoveringTaskbar = false;
      lastHoverX = null;
      hideTooltip();
      const jelly = getJelly();
      if (jelly) {
        jelly.isDragging = false;
        jelly.targetSx = 0;
        jelly.targetSy = 0;
        jelly.targetSkx = 0;
        jelly.targetSky = 0;
        jelly.targetRot = 0;
        jelly.targetLagX = 0;
        jelly.targetLagY = 0;
        jelly.wake();
      }
      if ((taskbarConfig.autohide || isFullscreenCovered) && !isDesktopActive && !isSettingsModalOpen && !isContextMenuOpen) {
        scheduleAutohide(isFullscreenCovered ? 400 : 800);
      }
    });
  });

  // =========================================================================
  // Рендеринг закреплённых приложений
  // =========================================================================
  function renderPinnedApps() {
    pinnedAppsList.innerHTML = '';

    (taskbarConfig.pinnedApps || []).forEach((pinned, index) => {
      const itemEl = document.createElement('div');
      itemEl.className = 'taskbar-item pinned-item';
      itemEl.dataset.pinId = pinned.id;
      itemEl.dataset.pinIndex = index;

      const matchingRunning = runningApps.find(r => isPathMatching(r.exePath, pinned.path));
      if (matchingRunning) {
        itemEl.dataset.hwnd = matchingRunning.hwnd;
        if (matchingRunning.isMinimized) {
          itemEl.classList.add('minimized');
        }
      }

      const iconImg = document.createElement('img');
      iconImg.className = 'app-icon-img';
      iconImg.src = (matchingRunning && matchingRunning.icon) ? matchingRunning.icon : (pinned.icon || 'assets/icons/app-default.svg');
      iconImg.alt = pinned.name;
      itemEl.appendChild(iconImg);

      if (matchingRunning) {
        const ind = document.createElement('div');
        ind.className = 'app-indicator ' + (matchingRunning.isActive ? 'active' : 'running');
        itemEl.appendChild(ind);
      }

      itemEl.addEventListener('click', () => {
        if (isDraggingPinned || Date.now() < suppressNextClickUntil) return;
        animateBounce(itemEl);
        if (matchingRunning) {
          postToHost({ type: 'activateWindow', hwnd: matchingRunning.hwnd, fallbackPath: pinned.path });
        } else {
          postToHost({ type: 'launchApp', path: pinned.path });
        }
      });

      itemEl.addEventListener('mouseenter', () => showTooltip(itemEl, pinned.name));
      itemEl.addEventListener('mouseleave', hideTooltip);

      itemEl.addEventListener('contextmenu', (e) => {
        e.preventDefault();
        e.stopPropagation();
        openContextMenu(e, {
          type: 'pinned',
          pinned: pinned,
          running: matchingRunning
        });
      });

      setupTaskbarIconDrag(itemEl, 'pinned', pinned.id, pinnedAppsList);
      pinnedAppsList.appendChild(itemEl);
    });

    updateDockHitRect();
  }

  // =========================================================================
  // Рендеринг запущенных приложений
  // =========================================================================
  function renderRunningApps() {
    runningAppsList.innerHTML = '';

    const unpinnedRunning = runningApps.filter(r => {
      return !(taskbarConfig.pinnedApps || []).some(p => isPathMatching(r.exePath, p.path));
    });

    // Поддерживаем пользовательский порядок запущенных приложений (перетаскивание ЛКМ)
    const activeHwnds = new Set(unpinnedRunning.map(a => String(a.hwnd)));
    runningAppOrder = runningAppOrder.filter(h => activeHwnds.has(h));
    unpinnedRunning.forEach(a => {
      const key = String(a.hwnd);
      if (!runningAppOrder.includes(key)) runningAppOrder.push(key);
    });
    unpinnedRunning.sort((a, b) => runningAppOrder.indexOf(String(a.hwnd)) - runningAppOrder.indexOf(String(b.hwnd)));

    appsDynamicDivider.style.display = unpinnedRunning.length > 0 ? 'block' : 'none';

    unpinnedRunning.forEach(app => {
      const itemEl = document.createElement('div');
      itemEl.className = 'taskbar-item running-item';
      itemEl.dataset.hwnd = app.hwnd;
      if (app.isMinimized) itemEl.classList.add('minimized');

      const iconImg = document.createElement('img');
      iconImg.className = 'app-icon-img';
      iconImg.src = app.icon || 'assets/icons/app-default.svg';
      iconImg.alt = app.title;
      itemEl.appendChild(iconImg);

      const ind = document.createElement('div');
      ind.className = 'app-indicator ' + (app.isActive ? 'active' : 'running');
      itemEl.appendChild(ind);

      itemEl.addEventListener('click', () => {
        if (isDraggingPinned || Date.now() < suppressNextClickUntil) return;
        animateBounce(itemEl);
        postToHost({ type: 'activateWindow', hwnd: app.hwnd });
      });

      itemEl.addEventListener('mouseenter', () => showTooltip(itemEl, app.title));
      itemEl.addEventListener('mouseleave', hideTooltip);

      itemEl.addEventListener('contextmenu', (e) => {
        e.preventDefault();
        e.stopPropagation();
        openContextMenu(e, {
          type: 'running',
          running: app
        });
      });

      setupTaskbarIconDrag(itemEl, 'running', String(app.hwnd), runningAppsList);
      runningAppsList.appendChild(itemEl);
    });

    updateDockHitRect();
  }

  function isPathMatching(pathA, pathB) {
    if (!pathA || !pathB) return false;
    const normA = pathA.toLowerCase().replace(/\\/g, '/');
    const normB = pathB.toLowerCase().replace(/\\/g, '/');
    const nameA = normA.split('/').pop();
    const nameB = normB.split('/').pop();
    return (normA === normB) || (nameA === nameB && nameA.length > 3);
  }

  // =========================================================================
  // Живое перетаскивание иконок таскбара при зажатии ЛКМ (закреплённые и запущенные)
  // =========================================================================
  function animateSiblingSlide(siblingEl, deltaX) {
    if (!siblingEl || Math.abs(deltaX) < 1) return;
    siblingEl.style.transition = 'none';
    siblingEl.style.transform = `translate3d(${deltaX.toFixed(1)}px, 0, 0)`;
    siblingEl.getBoundingClientRect(); // force reflow
    siblingEl.style.transition = 'transform 160ms cubic-bezier(0.22, 1, 0.36, 1)';
    siblingEl.style.transform = '';
    setTimeout(() => {
      if (!siblingEl.classList.contains('dragging')) {
        siblingEl.style.transition = '';
      }
    }, 170);
  }

  function setupTaskbarIconDrag(el, groupType, itemKey, containerEl) {
    el.addEventListener('pointerdown', (e) => {
      if (e.button !== 0) return;
      let didDrag = false;
      let reordered = false;
      const startX = e.clientX;
      const startY = e.clientY;
      let anchorX = startX;
      let offsetX = 0;

      try { el.setPointerCapture(e.pointerId); } catch (_) {}

      function onPointerMove(moveEvent) {
        const dx = moveEvent.clientX - startX;
        const dy = moveEvent.clientY - startY;

        if (!didDrag && Math.hypot(dx, dy) > 6) {
          didDrag = true;
          isDraggingPinned = true;
          draggedPinId = itemKey;
          anchorX = moveEvent.clientX;
          el.classList.add('dragging');
          hideTooltip();
        }

        if (!didDrag) return;

        offsetX = moveEvent.clientX - anchorX;

        // Проверяем перестановку с левым соседом
        const prev = el.previousElementSibling;
        if (prev) {
          const prevRect = prev.getBoundingClientRect();
          if (moveEvent.clientX < prevRect.left + prevRect.width * 0.55) {
            const elSlotBefore = el.getBoundingClientRect().left - offsetX;
            const prevBefore = prevRect.left;
            containerEl.insertBefore(el, prev);
            const elSlotAfter = el.getBoundingClientRect().left - offsetX;
            const prevAfter = prev.getBoundingClientRect().left;
            anchorX += (elSlotAfter - elSlotBefore);
            offsetX = moveEvent.clientX - anchorX;
            animateSiblingSlide(prev, prevBefore - prevAfter);
            reordered = true;
            if (dockJelly) dockJelly.impulse(0.32, -0.22, 0, 0);
          }
        }

        // Проверяем перестановку с правым соседом
        const next = el.nextElementSibling;
        if (next) {
          const nextRect = next.getBoundingClientRect();
          if (moveEvent.clientX > nextRect.left + nextRect.width * 0.45) {
            const elSlotBefore = el.getBoundingClientRect().left - offsetX;
            const nextBefore = nextRect.left;
            containerEl.insertBefore(next, el);
            const elSlotAfter = el.getBoundingClientRect().left - offsetX;
            const nextAfter = next.getBoundingClientRect().left;
            anchorX += (elSlotAfter - elSlotBefore);
            offsetX = moveEvent.clientX - anchorX;
            animateSiblingSlide(next, nextBefore - nextAfter);
            reordered = true;
            if (dockJelly) dockJelly.impulse(-0.32, -0.22, 0, 0);
          }
        }

        const clampedOffset = Math.max(-72, Math.min(72, offsetX));
        el.style.transform = `translate3d(${clampedOffset.toFixed(1)}px, -3px, 0) scale(1.14)`;
      }

      function onPointerUp(upEvent) {
        window.removeEventListener('pointermove', onPointerMove);
        window.removeEventListener('pointerup', onPointerUp);
        window.removeEventListener('pointercancel', onPointerUp);
        try { if (upEvent && upEvent.pointerId) el.releasePointerCapture(upEvent.pointerId); } catch (_) {}

        if (didDrag) {
          suppressNextClickUntil = Date.now() + 260;
          el.classList.remove('dragging');
          el.style.transform = '';
          isDraggingPinned = false;
          draggedPinId = null;

          if (reordered) {
            if (groupType === 'pinned') {
              const newIds = Array.from(containerEl.children).map(c => c.dataset.pinId).filter(Boolean);
              const byId = new Map((taskbarConfig.pinnedApps || []).map(p => [p.id, p]));
              const reorderedList = [];
              newIds.forEach(id => { if (byId.has(id)) reorderedList.push(byId.get(id)); });
              // Добавляем на случай расхождения
              (taskbarConfig.pinnedApps || []).forEach(p => { if (!reorderedList.includes(p)) reorderedList.push(p); });
              taskbarConfig.pinnedApps = reorderedList;
              saveConfig();
            } else if (groupType === 'running') {
              runningAppOrder = Array.from(containerEl.children)
                .map(c => String(c.dataset.hwnd || ''))
                .filter(Boolean);
            }
            if (dockJelly) dockJelly.impulse(0.9, -0.75, 0, 0);
          }

          updateDockHitRect();
        }
      }

      window.addEventListener('pointermove', onPointerMove);
      window.addEventListener('pointerup', onPointerUp);
      window.addEventListener('pointercancel', onPointerUp);
    });
  }

  // =========================================================================
  // Анимации (Желейная пружинная физика дока, трея и иконок)
  // =========================================================================
  // Защита от перерисовки DOM во время клика по иконке (иначе innerHTML='' срывает событие click!)
  taskbarContainer.addEventListener('pointerdown', () => {
    isPointerDownOnDock = true;
  }, true);

  const releaseDockPointer = () => {
    if (!isPointerDownOnDock) return;
    isPointerDownOnDock = false;
    if (pendingAppsRender && !isDraggingPinned) {
      pendingAppsRender = false;
      setTimeout(() => {
        if (!isPointerDownOnDock && !isDraggingPinned) {
          renderPinnedApps();
          renderRunningApps();
        }
      }, 60);
    }
  };
  window.addEventListener('pointerup', releaseDockPointer, true);
  window.addEventListener('pointercancel', releaseDockPointer, true);

  const dockJelly = window.WDCJelly
    ? new window.WDCJelly.JellyBody(taskbarContainer, {
        stiffness: 205,
        damping: 10.5,
        maxStretch: 0.08,
        maxSkewX: 4.5,
        maxSkewY: 1.8,
        maxRotate: 1.6,
        maxLag: 6,
        onSettle: updateDockHitRect
      })
    : null;
  const trayJelly = window.WDCJelly
    ? new window.WDCJelly.JellyBody(taskbarTrayContainer, {
        stiffness: 205,
        damping: 10.5,
        maxStretch: 0.10,
        maxSkewX: 5.0,
        maxSkewY: 2.0,
        maxRotate: 2.0,
        maxLag: 6,
        onSettle: updateTrayHitRect
      })
    : null;

  const iconJellyMap = new WeakMap();

  function getIconJelly(el) {
    if (!window.WDCJelly || !el) return null;
    let body = iconJellyMap.get(el);
    if (!body) {
      body = new window.WDCJelly.JellyBody(el, {
        stiffness: 230,
        damping: 10.5,
        maxStretch: 0.24,
        maxSkewX: 8,
        maxRotate: 5,
        maxLag: 4
      });
      iconJellyMap.set(el, body);
    }
    return body;
  }

  function animateBounce(targetEl) {
    // Направленный желейный импульс на док/трей в зависимости от стороны клика
    const hostEl = taskbarContainer.contains(targetEl)
      ? taskbarContainer
      : (taskbarTrayContainer.contains(targetEl) ? taskbarTrayContainer : null);
    const hostJelly = hostEl === taskbarContainer ? dockJelly : (hostEl === taskbarTrayContainer ? trayJelly : null);

    if (hostEl && hostJelly) {
      const hostRect = hostEl.getBoundingClientRect();
      const targetRect = targetEl.getBoundingClientRect();
      const rel = hostRect.width > 0
        ? ((targetRect.left + targetRect.width / 2) - (hostRect.left + hostRect.width / 2)) / (hostRect.width / 2)
        : 0;
      hostJelly.impulse(1.15, -0.95, -rel * 14, rel * 6);
    }

    // Желейный прыжок самой нажатой иконки
    const iconJelly = getIconJelly(targetEl);
    if (iconJelly) {
      iconJelly.impulse(2.4, -2.1, 0, 0);
    } else if (window.anime) {
      window.anime({
        targets: targetEl,
        scale: [1, 0.88, 1.08, 1],
        duration: 350,
        easing: 'easeInOutQuad'
      });
    }
  }

  function animateTaskbarEntrance() {
    if (window.anime) {
      window.anime({
        targets: [taskbarContainer, taskbarTrayContainer],
        translateY: [32, 0],
        opacity: [0, 1],
        duration: 420,
        delay: window.anime.stagger(60),
        easing: 'easeOutCubic',
        complete: () => {
          taskbarContainer.style.transform = '';
          taskbarContainer.style.opacity = '';
          taskbarTrayContainer.style.transform = '';
          taskbarTrayContainer.style.opacity = '';
          updateAllHitRects();
        }
      });
      setTimeout(updateAllHitRects, 520);
    } else {
      updateAllHitRects();
    }
  }

  // =========================================================================
  // Тултип
  // =========================================================================
  function showTooltip(targetEl, text) {
    if (!text || isDraggingPinned || isContextMenuOpen || isSettingsModalOpen) return;
    const rect = targetEl.getBoundingClientRect();
    taskbarTooltip.textContent = text;
    taskbarTooltip.style.display = 'block';
    const tw = taskbarTooltip.offsetWidth || 80;
    const rawLeft = Math.round(rect.left + rect.width / 2 - tw / 2);
    const clampedLeft = Math.max(8, Math.min(window.innerWidth - tw - 8, rawLeft));
    taskbarTooltip.style.left = clampedLeft + 'px';
    if (trayOverflowPopup && trayOverflowPopup.contains(targetEl)) {
      taskbarTooltip.style.bottom = 'auto';
      taskbarTooltip.style.top = Math.max(6, Math.round(rect.top - 32)) + 'px';
    } else {
      taskbarTooltip.style.top = 'auto';
      taskbarTooltip.style.bottom = 'calc(var(--bottom-margin, 8px) + 66px)';
    }

    if (window.anime) {
      window.anime.remove(taskbarTooltip);
      window.anime({
        targets: taskbarTooltip,
        opacity: [0, 1],
        translateY: [4, 0],
        duration: 150,
        easing: 'easeOutCubic'
      });
    }
  }

  function hideTooltip() {
    if (window.anime) {
      window.anime.remove(taskbarTooltip);
    }
    taskbarTooltip.style.display = 'none';
  }

  window.addEventListener('blur', hideTooltip);

  // =========================================================================
  // Контекстное меню
  // =========================================================================
  function openContextMenu(e, target) {
    activeContextTarget = target;
    hideTooltip();
    isContextMenuOpen = true;

    let title = 'Панель задач';
    let isPinned = false;
    let hasRunning = false;
    let isTrayApp = (target.type === 'trayApp');
    let isApp = (target.type === 'pinned' || target.type === 'running' || isTrayApp);

    if (target.type === 'pinned') {
      title = target.pinned.name;
      isPinned = true;
      hasRunning = !!target.running;
    } else if (target.type === 'running') {
      title = target.running.title || target.running.exePath.split('\\').pop();
      isPinned = false;
      hasRunning = true;
    } else if (isTrayApp && target.trayApp) {
      title = target.trayApp.name || target.trayApp.exePath.split('\\').pop();
      isPinned = (taskbarConfig.pinnedApps || []).some(p => isPathMatching(p.path, target.trayApp.exePath));
      hasRunning = true;
    }

    ctxMenuTitle.textContent = title;
    ctxActionOpen.style.display = isApp ? 'flex' : 'none';
    ctxActionMinimize.style.display = (hasRunning && !isTrayApp) ? 'flex' : 'none';
    ctxActionClose.style.display = hasRunning ? 'flex' : 'none';
    ctxActionClose.querySelector('span').textContent = isTrayApp ? 'Завершить программу' : 'Закрыть окно';
    ctxDivApp.style.display = isApp ? 'block' : 'none';
    if (ctxActionNativeTray) ctxActionNativeTray.style.display = isTrayApp ? 'flex' : 'none';
    ctxActionPin.style.display = isApp ? 'flex' : 'none';
    ctxPinLabel.textContent = isPinned ? 'Открепить от панели задач' : 'Закрепить на панели задач';
    ctxActionAdmin.style.display = isApp ? 'flex' : 'none';
    ctxActionExplorer.style.display = isApp ? 'flex' : 'none';

    taskbarContextMenu.style.display = 'flex';
    postToHost({ type: 'setTaskbarExpanded', expanded: true });
    const menuWidth = taskbarContextMenu.offsetWidth || 240;
    const menuHeight = taskbarContextMenu.offsetHeight || 260;

    let posX = e.clientX - menuWidth / 2;
    if (posX < 10) posX = 10;
    if (posX + menuWidth > window.innerWidth - 10) posX = window.innerWidth - menuWidth - 10;

    taskbarContextMenu.style.left = posX + 'px';
    taskbarContextMenu.style.top = 'auto';
    taskbarContextMenu.style.bottom = 'calc(var(--bottom-margin, 8px) + 68px)';

    updateMenuHitRect(true);

    if (window.anime) {
      window.anime({
        targets: taskbarContextMenu,
        opacity: [0, 1],
        scale: [0.94, 1],
        duration: 180,
        easing: 'easeOutCubic'
      });
    }
  }

  function closeContextMenu() {
    if (!isContextMenuOpen) return;
    taskbarContextMenu.style.display = 'none';
    isContextMenuOpen = false;
    activeContextTarget = null;
    updateMenuHitRect(false);

    if (!isSettingsModalOpen) {
      postToHost({ type: 'setTaskbarExpanded', expanded: false });
    }
    setTimeout(updateAllHitRects, 60);

    if ((taskbarConfig.autohide || isFullscreenCovered) && !isDesktopActive) {
      scheduleAutohide(300);
    }
  }

  [taskbarContainer, taskbarTrayContainer].forEach(el => {
    el.addEventListener('contextmenu', (e) => {
      if (e.target.closest('.taskbar-item')) return;
      e.preventDefault();
      openContextMenu(e, { type: 'empty' });
    });
  });

  window.addEventListener('click', (e) => {
    if (isContextMenuOpen && !taskbarContextMenu.contains(e.target)) {
      closeContextMenu();
    }
    if (isCalendarOpen && trayCalendarPopup && !trayCalendarPopup.contains(e.target) && !clockItemEl.contains(e.target)) {
      closeCalendarPopup();
    }
    if (isBluetoothOpen && trayBluetoothPopup && !trayBluetoothPopup.contains(e.target) && (!trayBluetoothBtn || !trayBluetoothBtn.contains(e.target))) {
      closeBluetoothPopup();
    }
  });

  window.addEventListener('keydown', (e) => {
    if (e.key === 'Escape') {
      if (isCalendarOpen) closeCalendarPopup();
      if (isBluetoothOpen) closeBluetoothPopup();
    }
  });

  // Действия контекстного меню
  ctxActionOpen.addEventListener('click', () => {
    if (!activeContextTarget) return;
    if (activeContextTarget.type === 'trayApp' && activeContextTarget.trayApp) {
      postToHost({ type: 'activateTrayApp', pid: activeContextTarget.trayApp.pid, exePath: activeContextTarget.trayApp.exePath });
    } else if (activeContextTarget.running) {
      postToHost({ type: 'activateWindow', hwnd: activeContextTarget.running.hwnd });
    } else if (activeContextTarget.pinned) {
      postToHost({ type: 'launchApp', path: activeContextTarget.pinned.path });
    }
    closeContextMenu();
  });

  if (ctxActionNativeTray) {
    ctxActionNativeTray.addEventListener('click', () => {
      closeContextMenu();
      postToHost({ type: 'toggleTrayOverflow' });
    });
  }

  ctxActionMinimize.addEventListener('click', () => {
    if (activeContextTarget && activeContextTarget.running) {
      postToHost({ type: 'minimizeWindow', hwnd: activeContextTarget.running.hwnd });
    }
    closeContextMenu();
  });

  ctxActionClose.addEventListener('click', () => {
    if (activeContextTarget && activeContextTarget.type === 'trayApp' && activeContextTarget.trayApp) {
      postToHost({ type: 'terminateTrayApp', pid: activeContextTarget.trayApp.pid });
    } else if (activeContextTarget && activeContextTarget.running) {
      postToHost({ type: 'closeWindow', hwnd: activeContextTarget.running.hwnd });
    }
    closeContextMenu();
  });

  ctxActionPin.addEventListener('click', () => {
    if (!activeContextTarget) return;
    if (activeContextTarget.type === 'pinned') {
      const idx = taskbarConfig.pinnedApps.findIndex(p => p.id === activeContextTarget.pinned.id);
      if (idx !== -1) {
        taskbarConfig.pinnedApps.splice(idx, 1);
        if (isPointerDownOnDock || isDraggingPinned) {
          pendingAppsRender = true;
        } else {
          renderPinnedApps();
          renderRunningApps();
          requestAnimationFrame(updateDockHitRect);
        }
        saveConfig();
      }
    } else if (activeContextTarget.type === 'trayApp' && activeContextTarget.trayApp) {
      const t = activeContextTarget.trayApp;
      const existingIdx = taskbarConfig.pinnedApps.findIndex(p => isPathMatching(p.path, t.exePath));
      if (existingIdx !== -1) {
        taskbarConfig.pinnedApps.splice(existingIdx, 1);
      } else {
        taskbarConfig.pinnedApps.push({
          id: 'pin_' + Date.now(),
          name: t.name || t.exePath.split('\\').pop(),
          path: t.exePath,
          icon: t.icon
        });
      }
      renderPinnedApps();
      renderRunningApps();
      requestAnimationFrame(updateDockHitRect);
      saveConfig();
    } else if (activeContextTarget.type === 'running') {
      const r = activeContextTarget.running;
      const newPin = {
        id: 'pin_' + Date.now(),
        name: r.title || r.exePath.split('\\').pop(),
        path: r.exePath,
        icon: r.icon
      };
      taskbarConfig.pinnedApps.push(newPin);
      renderPinnedApps();
      renderRunningApps();
      saveConfig();
    }
    closeContextMenu();
  });

  ctxActionAdmin.addEventListener('click', () => {
    if (!activeContextTarget) return;
    const path = activeContextTarget.pinned ? activeContextTarget.pinned.path
      : (activeContextTarget.trayApp ? activeContextTarget.trayApp.exePath : (activeContextTarget.running ? activeContextTarget.running.exePath : ''));
    if (path) {
      postToHost({ type: 'launchApp', path: path, admin: true });
    }
    closeContextMenu();
  });

  ctxActionExplorer.addEventListener('click', () => {
    if (!activeContextTarget) return;
    const path = activeContextTarget.pinned ? activeContextTarget.pinned.path
      : (activeContextTarget.trayApp ? activeContextTarget.trayApp.exePath : (activeContextTarget.running ? activeContextTarget.running.exePath : ''));
    if (path) {
      postToHost({ type: 'openInExplorer', path: path });
    }
    closeContextMenu();
  });

  const ctxActionCreateFolder = document.getElementById('ctx-action-create-folder');
  if (ctxActionCreateFolder) {
    ctxActionCreateFolder.addEventListener('click', () => {
      postToHost({ type: 'createFolder' });
      closeContextMenu();
    });
  }

  const ctxActionAddApp = document.getElementById('ctx-action-add-app');
  if (ctxActionAddApp) {
    ctxActionAddApp.addEventListener('click', () => {
      closeContextMenu();
      postToHost({ type: 'browseAndPinApp' });
    });
  }

  const addAppBtn = document.getElementById('taskbar-add-app-btn');
  if (addAppBtn) {
    addAppBtn.addEventListener('click', (e) => {
      e.stopPropagation();
      animateBounce(addAppBtn);
      postToHost({ type: 'browseAndPinApp' });
    });
    addAppBtn.addEventListener('mouseenter', () => showTooltip(addAppBtn, 'Добавить и закрепить приложение'));
    addAppBtn.addEventListener('mouseleave', hideTooltip);
  }

  ctxActionTaskmgr.addEventListener('click', () => {
    postToHost({ type: 'openTaskManager' });
    closeContextMenu();
  });

  ctxActionToggleWin.addEventListener('click', () => {
    taskbarConfig.replaceWindowsTaskbar = !taskbarConfig.replaceWindowsTaskbar;
    ctxWinTbLabel.textContent = taskbarConfig.replaceWindowsTaskbar ? 'Вернуть стандартную панель задач' : 'Скрыть панель задач Windows';
    postToHost({ type: 'toggleWindowsTaskbar', hide: taskbarConfig.replaceWindowsTaskbar });
    saveConfig();
    closeContextMenu();
  });

  ctxActionTaskbarSettings.addEventListener('click', () => {
    closeContextMenu();
    openSettingsModal();
  });

  // =========================================================================
  // Модальное окно настроек (Settings Modal)
  // =========================================================================
  function openSettingsModal() {
    isSettingsModalOpen = true;
    showTaskbar();
    syncModalUI();
    postToHost({ type: 'setTaskbarExpanded', expanded: true });
    settingsModal.style.display = 'flex';
    updateModalHitRect(true);
    setTimeout(updateAllHitRects, 60);
  }

  function closeSettingsModal() {
    isSettingsModalOpen = false;
    settingsModal.style.display = 'none';
    updateModalHitRect(false);

    if (!isContextMenuOpen) {
      postToHost({ type: 'setTaskbarExpanded', expanded: false });
    }
    setTimeout(updateAllHitRects, 60);

    if ((taskbarConfig.autohide || isFullscreenCovered) && !isDesktopActive) {
      scheduleAutohide(350);
    }
  }

  modalCloseBtn.addEventListener('click', closeSettingsModal);

  settingsBtn.addEventListener('click', () => {
    animateBounce(settingsBtn);
    if (isSettingsModalOpen) {
      closeSettingsModal();
    } else {
      openSettingsModal();
    }
  });

  // Переключение выравнивания (Left / Center)
  ctrlAlignment.querySelectorAll('.seg-btn').forEach(btn => {
    btn.addEventListener('click', () => {
      taskbarConfig.alignment = btn.dataset.value;
      applyTaskbarConfig();
      saveConfig();
    });
  });

  // Переключение позиции трея (Right / Dock)
  if (ctrlTrayPos) {
    ctrlTrayPos.querySelectorAll('.seg-btn').forEach(btn => {
      btn.addEventListener('click', () => {
        taskbarConfig.trayPosition = btn.dataset.value;
        applyTaskbarConfig();
        saveConfig();
      });
    });
  }

  // Переключение отступа (0 / 8 / 14)
  ctrlMargin.querySelectorAll('.seg-btn').forEach(btn => {
    btn.addEventListener('click', () => {
      taskbarConfig.bottomMargin = parseInt(btn.dataset.value) || 0;
      applyTaskbarConfig();
      saveConfig();
    });
  });

  // Свитч автоскрытия
  toggleAutohide.addEventListener('change', () => {
    taskbarConfig.autohide = toggleAutohide.checked;
    if (!taskbarConfig.autohide) {
      showTaskbar();
    } else if (!isDesktopActive && !isSettingsModalOpen) {
      scheduleAutohide(300);
    }
    saveConfig();
  });

  // Свитч скрытия Windows панели
  toggleReplaceWin.addEventListener('change', () => {
    taskbarConfig.replaceWindowsTaskbar = toggleReplaceWin.checked;
    ctxWinTbLabel.textContent = taskbarConfig.replaceWindowsTaskbar ? 'Вернуть стандартную панель задач' : 'Скрыть панель задач Windows';
    postToHost({ type: 'toggleWindowsTaskbar', hide: taskbarConfig.replaceWindowsTaskbar });
    saveConfig();
  });

  // Свитчи виджетов
  toggleShowStart.addEventListener('change', () => {
    taskbarConfig.showStart = toggleShowStart.checked;
    applyTaskbarConfig();
    saveConfig();
  });

  toggleShowSearch.addEventListener('change', () => {
    taskbarConfig.showSearch = toggleShowSearch.checked;
    applyTaskbarConfig();
    saveConfig();
  });

  toggleShowWeather.addEventListener('change', () => {
    taskbarConfig.showWeather = toggleShowWeather.checked;
    applyTaskbarConfig();
    saveConfig();
  });

  toggleShowBattery.addEventListener('change', () => {
    taskbarConfig.showBattery = toggleShowBattery.checked;
    applyTaskbarConfig();
    saveConfig();
  });

  toggleShowVolume.addEventListener('change', () => {
    taskbarConfig.showVolume = toggleShowVolume.checked;
    applyTaskbarConfig();
    saveConfig();
  });

  toggleShowClock.addEventListener('change', () => {
    taskbarConfig.showClock = toggleShowClock.checked;
    applyTaskbarConfig();
    saveConfig();
  });

  toggleShowDesktop.addEventListener('change', () => {
    taskbarConfig.showDesktopButton = toggleShowDesktop.checked;
    applyTaskbarConfig();
    saveConfig();
  });

  // Выбор акцентного цвета
  colorPalette.querySelectorAll('.color-circle').forEach(circle => {
    circle.addEventListener('click', () => {
      taskbarConfig.accentColor = circle.dataset.color;
      applyTaskbarConfig();
      saveConfig();
    });
  });

  // Закрытие по Escape и клику мимо окна трея
  window.addEventListener('keydown', (e) => {
    if (e.key === 'Escape') {
      if (isSettingsModalOpen) closeSettingsModal();
      if (isContextMenuOpen) closeContextMenu();
      if (isTrayOverflowOpen) closeTrayOverflowPopup();
    }
  });

  window.addEventListener('pointerdown', (e) => {
    if (!isTrayOverflowOpen) return;
    if (trayOverflowPopup && trayOverflowPopup.contains(e.target)) return;
    if (trayOverflowBtn && trayOverflowBtn.contains(e.target)) return;
    closeTrayOverflowPopup();
  });

  // =========================================================================
  // Реальная погода (геолокация по IP + Open-Meteo API, обновление раз в 15 мин)
  // =========================================================================
  const weatherTextEl = document.getElementById('weather-text');
  const weatherIconSvg = document.getElementById('weather-icon-svg');

  function describeWeatherCode(code) {
    if (code === 0) return { label: 'Ясно', color: '#FFB020', type: 'sun' };
    if (code <= 2) return { label: 'Переменная облачность', color: '#FBBF24', type: 'partly' };
    if (code === 3) return { label: 'Пасмурно', color: '#CBD5E1', type: 'cloud' };
    if (code === 45 || code === 48) return { label: 'Туман', color: '#94A3B8', type: 'cloud' };
    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return { label: 'Дождь', color: '#38BDF8', type: 'rain' };
    if ((code >= 71 && code <= 77) || code === 85 || code === 86) return { label: 'Снег', color: '#E0F2FE', type: 'snow' };
    if (code >= 95) return { label: 'Гроза', color: '#FACC15', type: 'rain' };
    return { label: 'Облачно', color: '#CBD5E1', type: 'cloud' };
  }

  function renderWeatherIcon(info) {
    if (!weatherIconSvg) return;
    weatherIconSvg.setAttribute('stroke', info.color);
    if (info.type === 'sun') {
      weatherIconSvg.innerHTML = '<circle cx="12" cy="12" r="5"></circle><line x1="12" y1="1" x2="12" y2="3"></line><line x1="12" y1="21" x2="12" y2="23"></line><line x1="4.22" y1="4.22" x2="5.64" y2="5.64"></line><line x1="18.36" y1="18.36" x2="19.78" y2="19.78"></line><line x1="1" y1="12" x2="3" y2="12"></line><line x1="21" y1="12" x2="23" y2="12"></line><line x1="4.22" y1="19.78" x2="5.64" y2="18.36"></line><line x1="18.36" y1="5.64" x2="19.78" y2="4.22"></line>';
    } else if (info.type === 'rain') {
      weatherIconSvg.innerHTML = '<path d="M18 10h-1.26A8 8 0 1 0 9 20h9a5 5 0 0 0 0-10z"></path><line x1="8" y1="19" x2="7" y2="22"></line><line x1="12" y1="19" x2="11" y2="22"></line><line x1="16" y1="19" x2="15" y2="22"></line>';
    } else if (info.type === 'snow') {
      weatherIconSvg.innerHTML = '<path d="M18 10h-1.26A8 8 0 1 0 9 20h9a5 5 0 0 0 0-10z"></path><circle cx="9" cy="21" r="1" fill="currentColor"></circle><circle cx="13" cy="21" r="1" fill="currentColor"></circle><circle cx="17" cy="21" r="1" fill="currentColor"></circle>';
    } else {
      weatherIconSvg.innerHTML = '<path d="M18 10h-1.26A8 8 0 1 0 9 20h9a5 5 0 0 0 0-10z"></path>';
    }
  }

  async function fetchLiveWeather() {
    if (!weatherTextEl) return;
    let lat = null, lon = null, city = '';

    try {
      const geoResp = await fetch('https://get.geojs.io/v1/ip/geo.json');
      if (geoResp.ok) {
        const geo = await geoResp.json();
        lat = parseFloat(geo.latitude);
        lon = parseFloat(geo.longitude);
        city = geo.city || '';
      }
    } catch (_) {}

    if (lat === null || isNaN(lat) || lon === null || isNaN(lon)) {
      try {
        const geoResp2 = await fetch('https://ipwho.is/');
        if (geoResp2.ok) {
          const geo2 = await geoResp2.json();
          lat = parseFloat(geo2.latitude);
          lon = parseFloat(geo2.longitude);
          city = geo2.city || '';
        }
      } catch (_) {}
    }

    if (lat !== null && !isNaN(lat) && lon !== null && !isNaN(lon)) {
      try {
        const wResp = await fetch(`https://api.open-meteo.com/v1/forecast?latitude=${lat}&longitude=${lon}&current=temperature_2m,weather_code&timezone=auto`);
        if (wResp.ok) {
          const w = await wResp.json();
          if (w && w.current && typeof w.current.temperature_2m === 'number') {
            const temp = Math.round(w.current.temperature_2m);
            const signStr = temp > 0 ? `+${temp}°` : `${temp}°`;
            const info = describeWeatherCode(w.current.weather_code);
            weatherTextEl.textContent = signStr;
            renderWeatherIcon(info);
            if (weatherItemEl) {
              weatherItemEl.title = `${city ? city + ': ' : ''}${signStr}C, ${info.label}`;
            }
            updateTrayHitRect();
            return;
          }
        }
      } catch (_) {}
    }

    // Фолбэк через wttr.in, если Open-Meteo недоступен
    try {
      const wttr = await fetch('https://wttr.in/?format=j1');
      if (wttr.ok) {
        const data = await wttr.json();
        const curr = data && data.current_condition && data.current_condition[0];
        if (curr && curr.temp_C !== undefined) {
          const temp = Math.round(parseFloat(curr.temp_C));
          const signStr = temp > 0 ? `+${temp}°` : `${temp}°`;
          weatherTextEl.textContent = signStr;
          if (weatherItemEl) {
            weatherItemEl.title = `Погода: ${signStr}C`;
          }
          updateTrayHitRect();
        }
      }
    } catch (_) {}
  }

  if (weatherItemEl) {
    weatherItemEl.addEventListener('click', () => {
      animateBounce(weatherItemEl);
      fetchLiveWeather();
    });
  }
  fetchLiveWeather();
  setInterval(fetchLiveWeather, 15 * 60 * 1000);

  // =========================================================================
  // Часы и действия
  // =========================================================================
  function updateClock() {
    const now = new Date();
    const hours = String(now.getHours()).padStart(2, '0');
    const minutes = String(now.getMinutes()).padStart(2, '0');
    const seconds = String(now.getSeconds()).padStart(2, '0');
    clockTimeEl.textContent = `${hours}:${minutes}`;

    const months = ['янв', 'фев', 'мар', 'апр', 'мая', 'июн', 'июл', 'авг', 'сен', 'окт', 'ноя', 'дек'];
    clockDateEl.textContent = `${now.getDate()} ${months[now.getMonth()]}`;

    if (isCalendarOpen && calLiveTimeEl && calLiveDateEl) {
      calLiveTimeEl.textContent = `${hours}:${minutes}:${seconds}`;
      calLiveDateEl.textContent = `${CAL_DAYS_FULL[now.getDay()]}, ${now.getDate()} ${CAL_MONTHS_GEN[now.getMonth()]} ${now.getFullYear()}`;
    }
  }
  setInterval(updateClock, 1000);
  updateClock();

  if (clockItemEl) {
    clockItemEl.addEventListener('click', (e) => {
      e.stopPropagation();
      animateBounce(clockItemEl);
      if (isCalendarOpen) closeCalendarPopup();
      else openCalendarPopup();
    });
  }
  if (calBtnPrev) {
    calBtnPrev.addEventListener('click', (e) => {
      e.stopPropagation();
      calViewMonth--;
      if (calViewMonth < 0) { calViewMonth = 11; calViewYear--; }
      renderCalendarGrid();
    });
  }
  if (calBtnNext) {
    calBtnNext.addEventListener('click', (e) => {
      e.stopPropagation();
      calViewMonth++;
      if (calViewMonth > 11) { calViewMonth = 0; calViewYear++; }
      renderCalendarGrid();
    });
  }
  if (calBtnToday) {
    calBtnToday.addEventListener('click', (e) => {
      e.stopPropagation();
      const now = new Date();
      calViewYear = now.getFullYear();
      calViewMonth = now.getMonth();
      calSelectedDate = now;
      renderCalendarGrid();
    });
  }
  if (trayCalendarPopup) {
    trayCalendarPopup.addEventListener('wheel', (e) => {
      e.preventDefault();
      if (e.deltaY > 0) {
        calViewMonth++;
        if (calViewMonth > 11) { calViewMonth = 0; calViewYear++; }
      } else {
        calViewMonth--;
        if (calViewMonth < 0) { calViewMonth = 11; calViewYear--; }
      }
      renderCalendarGrid();
    }, { passive: false });
  }

  // Кнопка «Пуск»
  startBtn.addEventListener('click', () => {
    animateBounce(startBtn);
    postToHost({ type: 'toggleStartMenu' });
  });

  // Кнопка «Поиск»
  searchBtn.addEventListener('click', () => {
    animateBounce(searchBtn);
    postToHost({ type: 'toggleSearch' });
  });

  // Кнопка «Свернуть всё» (Win+D)
  showDesktopBtn.addEventListener('click', () => {
    animateBounce(showDesktopBtn);
    postToHost({ type: 'toggleShowDesktop' });
  });

  // Кнопка «Скрытые значки трея» (^) — кастомное Liquid Glass окно
  if (trayOverflowBtn) {
    trayOverflowBtn.addEventListener('click', (e) => {
      e.stopPropagation();
      animateBounce(trayOverflowBtn);
      if (isTrayOverflowOpen) {
        closeTrayOverflowPopup();
      } else {
        openTrayOverflowPopup();
      }
    });
    trayOverflowBtn.addEventListener('mouseenter', () => showTooltip(trayOverflowBtn, 'Скрытые значки'));
    trayOverflowBtn.addEventListener('mouseleave', hideTooltip);
  }

  // Кнопка «Сеть и Интернет» (иконка компьютера)
  const networkItemEl = document.getElementById('tray-network');
  if (networkItemEl) {
    const updateNetStatus = () => {
      const online = navigator.onLine !== false;
      networkItemEl.style.opacity = online ? '' : '0.45';
      networkItemEl.dataset.netLabel = online ? 'Сеть и Интернет (подключено)' : 'Нет подключения к сети';
    };
    updateNetStatus();
    window.addEventListener('online', updateNetStatus);
    window.addEventListener('offline', updateNetStatus);

    networkItemEl.addEventListener('click', (e) => {
      e.stopPropagation();
      animateBounce(networkItemEl);
      postToHost({ type: 'openNetworkSettings' });
    });
    networkItemEl.addEventListener('contextmenu', (e) => {
      e.preventDefault();
      e.stopPropagation();
      postToHost({ type: 'openNetworkAdapters' });
    });
    networkItemEl.addEventListener('mouseenter', () => {
      showTooltip(networkItemEl, networkItemEl.dataset.netLabel || 'Сеть и Интернет');
    });
    networkItemEl.addEventListener('mouseleave', hideTooltip);
  }

  if (trayBluetoothBtn) {
    trayBluetoothBtn.addEventListener('click', (e) => {
      e.stopPropagation();
      animateBounce(trayBluetoothBtn);
      if (isBluetoothOpen) closeBluetoothPopup();
      else openBluetoothPopup();
    });
    trayBluetoothBtn.addEventListener('mouseenter', () => {
      showTooltip(trayBluetoothBtn, trayBluetoothBtn.dataset.btTip || 'Bluetooth устройства');
    });
    trayBluetoothBtn.addEventListener('mouseleave', hideTooltip);
  }
  if (btBtnRefresh) {
    btBtnRefresh.addEventListener('click', (e) => {
      e.stopPropagation();
      btPendingAddrs.clear();
      postToHost({ type: 'getBluetoothDevices' });
    });
  }
  if (btBtnSettings) {
    btBtnSettings.addEventListener('click', (e) => {
      e.stopPropagation();
      closeBluetoothPopup();
      postToHost({ type: 'openBluetoothSettings' });
    });
  }

  // Клик по громкости
  volumeItemEl.addEventListener('click', () => {
    postToHost({ type: 'openSystemSettings' });
  });

  // =========================================================================
  // WebMessage от C++
  // =========================================================================
  if (isWebView2) {
    window.chrome.webview.addEventListener('message', (event) => {
      const data = event.data;
      if (!data || !data.type) return;

      if (data.type === 'initTaskbar') {
        if (typeof data.enabled === 'boolean') {
          isTaskbarEnabled = data.enabled;
        }
        if (data.config) {
          taskbarConfig = Object.assign(taskbarConfig, data.config);
          applyTaskbarConfig();
        }
        if (!isTaskbarEnabled) {
          taskbarContainer.style.display = 'none';
          taskbarTrayContainer.style.display = 'none';
          taskbarTriggerZone.style.display = 'none';
        } else {
          taskbarContainer.style.display = '';
          taskbarTrayContainer.style.display = '';
          taskbarTriggerZone.style.display = '';
        }
        renderPinnedApps();
        if (isTaskbarEnabled) animateTaskbarEntrance();
        postToHost({ type: 'uiReady' });

      } else if (data.type === 'taskbarEnabledChanged') {
        isTaskbarEnabled = !!data.enabled;
        if (!isTaskbarEnabled) {
          clearTimeout(autohideTimeout);
          closeContextMenu();
          closeSettingsModal();
          closeTrayOverflowPopup();
          closeCalendarPopup();
          closeBluetoothPopup();
          taskbarContainer.style.display = 'none';
          taskbarTrayContainer.style.display = 'none';
          taskbarTriggerZone.style.display = 'none';
        } else {
          taskbarContainer.style.display = '';
          taskbarTrayContainer.style.display = '';
          taskbarTriggerZone.style.display = '';
          showTaskbar();
          setTimeout(updateAllHitRects, 80);
        }

      } else if (data.type === 'bluetoothDevicesData') {
        renderBluetoothDevices(data);

      } else if (data.type === 'runningAppsChanged') {
        runningApps = data.apps || [];
        const prevDesktop = isDesktopActive;
        if (data.isDesktopActive !== undefined) {
          isDesktopActive = !!data.isDesktopActive;
          if (isDesktopActive) {
            showTaskbar();
          } else if (prevDesktop && !isDesktopActive) {
            // Фокус переключился с рабочего стола на окно сторонней программы
            if (taskbarConfig.autohide && !isMouseOverTaskbar()) {
              scheduleAutohide(1000);
            }
          }
        }
        if (isPointerDownOnDock || isDraggingPinned) {
          pendingAppsRender = true;
        } else {
          renderPinnedApps();
          renderRunningApps();
          requestAnimationFrame(updateDockHitRect);
        }

      } else if (data.type === 'desktopFocusChanged') {
        const prevDesktop = isDesktopActive;
        isDesktopActive = !!data.isDesktopActive;
        if (isDesktopActive) {
          showTaskbar();
        } else if (prevDesktop && !isDesktopActive) {
          if (taskbarConfig.autohide && !isMouseOverTaskbar()) {
            scheduleAutohide(1000);
          }
        }

      } else if (data.type === 'fullscreenStateChanged') {
        isFullscreenCovered = !!data.isCovered;
        if (isFullscreenCovered) {
          if (!isMouseOverTaskbar()) {
            scheduleAutohide(120);
          }
        } else {
          if (!taskbarConfig.autohide || isDesktopActive) {
            showTaskbar();
          }
        }

      } else if (data.type === 'requestShowTaskbar') {
        showTaskbar();
        if (isFullscreenCovered || taskbarConfig.autohide) {
          scheduleAutohide(1800);
        }

      } else if (data.type === 'hiddenTrayAppsData') {
        renderHiddenTrayApps(data.apps || []);

      } else if (data.type === 'customAppsPicked') {
        const picked = Array.isArray(data.apps) ? data.apps : [];
        if (!Array.isArray(taskbarConfig.pinnedApps)) taskbarConfig.pinnedApps = [];
        let addedCount = 0;
        picked.forEach(app => {
          if (!app || !app.path) return;
          const alreadyPinned = taskbarConfig.pinnedApps.some(p => isPathMatching(p.path, app.path));
          if (!alreadyPinned) {
            taskbarConfig.pinnedApps.push({
              id: app.id || ('pin_' + Date.now() + '_' + addedCount),
              name: app.name || app.path.split('\\').pop(),
              path: app.path,
              icon: app.icon || ''
            });
            addedCount++;
          }
        });
        if (addedCount > 0) {
          renderPinnedApps();
          renderRunningApps();
          saveConfig();
          requestAnimationFrame(updateDockHitRect);
          if (dockJelly) dockJelly.impulse(1.0, -0.8, 0, 0);
        }

      } else if (data.type === 'systemInfoChanged') {
        if (data.volume) {
          volumeTextEl.textContent = data.volume.isMuted ? 'Mute' : (data.volume.level + '%');
        }
        if (data.battery) {
          if (data.battery.hasBattery) {
            batteryItemEl.style.display = taskbarConfig.showBattery !== false ? 'flex' : 'none';
            batteryTextEl.textContent = data.battery.percent + '%';
            batteryLevelBar.style.width = Math.max(2, Math.round(data.battery.percent * 0.12)) + 'px';
            if (data.battery.isCharging) {
              batteryLevelBar.setAttribute('fill', '#FFD60A');
            } else if (data.battery.percent < 20) {
              batteryLevelBar.setAttribute('fill', '#FF453A');
            } else {
              batteryLevelBar.setAttribute('fill', '#30D158');
            }
          } else {
            batteryItemEl.style.display = 'none';
          }
        }
      }
    });
  }

  // Инициализация при загрузке DOM
  document.addEventListener('DOMContentLoaded', () => {
    postToHost({ type: 'init' });
    setTimeout(updateAllHitRects, 100);
    window.addEventListener('resize', updateAllHitRects);

    // КРИТИЧЕСКИ ВАЖНО: Сигнал uiReady в C++ после загрузки стилей и прозрачности
    requestAnimationFrame(() => {
      postToHost({ type: 'uiReady' });
    });
  });

})();
