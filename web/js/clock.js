/**
 * WDC (Windows Desktop Customizer) - Clock Widget Module
 * Author: Sade
 * High-precision time sync, dragging, anime.js animations, glass context menu, and C++ WebMessage sync.
 */

(function () {
  'use strict';

  // Состояние виджета часов
  const clockState = {
    id: 'clock',
    x: 100,
    y: 120,
    visible: true,
    format24: true,
    showSeconds: true,
    showDate: true,
    lang: 'ru', // 'ru' | 'en'
    theme: 'glass-dark', // 'glass-dark' | 'light' | 'accent'
    fontSize: 'standard', // 'compact' | 'standard' | 'large'
  };

  // DOM Элементы
  let widgetEl = null;
  let hoursEl = null;
  let minutesEl = null;
  let secondsEl = null;
  let secondsWrapEl = null;
  let ampmEl = null;
  let dateRowEl = null;
  let dateTextEl = null;
  let contextMenuEl = null;

  // Меню элементы
  let ctxFormatLabel = null;
  let ctxSecondsLabel = null;
  let ctxDateLabel = null;
  let ctxLangLabel = null;
  let ctxThemeLabel = null;
  let ctxSizeLabel = null;

  // Внутренние переменные
  let lastSecond = -1;
  let lastDay = -1;
  let isDragging = false;
  let dragStartX = 0;
  let dragStartY = 0;
  let initialLeft = 0;
  let initialTop = 0;
  let hasMoved = false;
  let rafId = null;

  const isWebView2 = window.chrome && window.chrome.webview;

  // Отправка сообщений в C++ хост
  function postToHost(msg) {
    if (isWebView2) {
      window.chrome.webview.postMessage(msg);
    } else {
      console.log('[WebMessage Mock -> C++ (Clock)]:', msg);
    }
  }

  // Локализация дней недели и месяцев
  const localeStrings = {
    ru: {
      weekdays: ['Воскресенье', 'Понедельник', 'Вторник', 'Среда', 'Четверг', 'Пятница', 'Суббота'],
      months: ['января', 'февраля', 'марта', 'апреля', 'мая', 'июня', 'июля', 'августа', 'сентября', 'октября', 'ноября', 'декабря'],
      format24: 'Формат: 24 часа',
      format12: 'Формат: 12 часов',
      secOn: 'Секунды: Вкл',
      secOff: 'Секунды: Выкл',
      dateOn: 'Дата: Вкл',
      dateOff: 'Дата: Выкл',
      langLabel: 'Язык: Русский',
      themeDark: 'Тема: Тёмное стекло',
      themeLight: 'Тема: Светлое стекло',
      themeAccent: 'Тема: Акцентный стиль',
      sizeStandard: 'Размер: Обычный',
      sizeCompact: 'Размер: Компактный',
      sizeLarge: 'Размер: Крупный',
      hide: 'Скрыть виджет'
    },
    en: {
      weekdays: ['Sunday', 'Monday', 'Tuesday', 'Wednesday', 'Thursday', 'Friday', 'Saturday'],
      months: ['January', 'February', 'March', 'April', 'May', 'June', 'July', 'August', 'September', 'October', 'November', 'December'],
      format24: 'Format: 24-Hour',
      format12: 'Format: 12-Hour',
      secOn: 'Seconds: On',
      secOff: 'Seconds: Off',
      dateOn: 'Date: On',
      dateOff: 'Date: Off',
      langLabel: 'Language: English',
      themeDark: 'Theme: Dark Glass',
      themeLight: 'Theme: Light Glass',
      themeAccent: 'Theme: Accent Glow',
      sizeStandard: 'Size: Standard',
      sizeCompact: 'Size: Compact',
      sizeLarge: 'Size: Large',
      hide: 'Hide Widget'
    }
  };

  // ==========================================================================
  // Инициализация
  // ==========================================================================
  function initClock() {
    widgetEl = document.getElementById('wdc-clock-widget');
    if (!widgetEl) return;

    hoursEl = document.getElementById('clock-hours');
    minutesEl = document.getElementById('clock-minutes');
    secondsEl = document.getElementById('clock-seconds');
    secondsWrapEl = document.getElementById('clock-seconds-wrap');
    ampmEl = document.getElementById('clock-ampm');
    dateRowEl = document.getElementById('clock-date-row');
    dateTextEl = document.getElementById('clock-date');
    contextMenuEl = document.getElementById('clock-context-menu');

    // Элементы контекстного меню
    ctxFormatLabel = document.getElementById('ctx-clock-format-label');
    ctxSecondsLabel = document.getElementById('ctx-clock-seconds-label');
    ctxDateLabel = document.getElementById('ctx-clock-date-label');
    ctxLangLabel = document.getElementById('ctx-clock-lang-label');
    ctxThemeLabel = document.getElementById('ctx-clock-theme-label');
    ctxSizeLabel = document.getElementById('ctx-clock-size-label');

    // Настройка событий мыши/перетаскивания
    setupDragging();

    // Настройка контекстного меню
    setupContextMenu();

    // Запуск цикла высокоточного обновления времени
    startTimeLoop();

    // Слушатель сообщений от C++ WebViewHost
    setupHostListeners();

    // Начальный запрос данных виджетов у C++
    postToHost({ type: 'getWidgets' });

    // Применение стилей и темы
    applyWidgetStyles();

    // Анимация плавного появления через anime.js
    if (window.anime) {
      anime({
        targets: widgetEl,
        scale: [0.9, 1],
        opacity: [0, 1],
        duration: 350,
        easing: 'easeOutCubic',
        complete: () => {
          reportHitRegion();
        }
      });
    } else {
      reportHitRegion();
    }
  }

  // ==========================================================================
  // Высокоточный цикл времени (requestAnimationFrame)
  // ==========================================================================
  function startTimeLoop() {
    function tick() {
      const now = new Date();
      const s = now.getSeconds();

      if (s !== lastSecond) {
        lastSecond = s;
        updateDisplay(now);
      }

      requestAnimationFrame(tick);
    }
    requestAnimationFrame(tick);
  }

  function updateDisplay(now) {
    if (!widgetEl) return;

    // 1. Часы и минуты
    let h = now.getHours();
    const m = now.getMinutes();
    const s = now.getSeconds();

    if (!clockState.format24) {
      const ampm = h >= 12 ? 'PM' : 'AM';
      h = h % 12;
      if (h === 0) h = 12;
      if (ampmEl) {
        ampmEl.textContent = ampm;
        ampmEl.style.display = 'inline-block';
      }
    } else {
      if (ampmEl) ampmEl.style.display = 'none';
    }

    const hStr = h < 10 ? '0' + h : String(h);
    const mStr = m < 10 ? '0' + m : String(m);
    const sStr = s < 10 ? '0' + s : String(s);

    if (hoursEl && hoursEl.textContent !== hStr) hoursEl.textContent = hStr;
    if (minutesEl && minutesEl.textContent !== mStr) minutesEl.textContent = mStr;

    // 2. Секунды и микро-пульсация
    if (clockState.showSeconds) {
      if (secondsWrapEl) secondsWrapEl.style.display = 'inline-flex';
      if (secondsEl) {
        secondsEl.textContent = sStr;

        // Микро-анимация пульсации секунды через anime.js (если есть) или класс
        if (window.anime) {
          anime({
            targets: secondsEl,
            scale: [1, 1.06, 1],
            duration: 260,
            easing: 'easeOutQuad'
          });
        } else {
          secondsEl.classList.remove('pulse-tick');
          void secondsEl.offsetWidth; // trigger reflow
          secondsEl.classList.add('pulse-tick');
        }
      }
    } else {
      if (secondsWrapEl) secondsWrapEl.style.display = 'none';
    }

    // 3. Дата
    const day = now.getDate();
    if (day !== lastDay || (dateTextEl && !dateTextEl.textContent)) {
      lastDay = day;
      updateDateText(now);
    }
  }

  function updateDateText(now) {
    if (!clockState.showDate) {
      if (dateRowEl) dateRowEl.style.display = 'none';
      return;
    }
    if (dateRowEl) dateRowEl.style.display = 'flex';

    const lang = clockState.lang === 'en' ? 'en' : 'ru';
    const loc = localeStrings[lang];

    const weekday = loc.weekdays[now.getDay()];
    const day = now.getDate();
    const month = loc.months[now.getMonth()];

    if (dateTextEl) {
      if (lang === 'en') {
        dateTextEl.textContent = `${weekday}, ${month} ${day}`;
      } else {
        dateTextEl.textContent = `${weekday}, ${day} ${month}`;
      }
    }
  }

  // ==========================================================================
  // Применение настроек стилей и темы
  // ==========================================================================
  function applyWidgetStyles() {
    if (!widgetEl) return;

    // Позиция
    widgetEl.style.left = `${clockState.x}px`;
    widgetEl.style.top = `${clockState.y}px`;

    // Видимость
    widgetEl.style.display = clockState.visible ? 'inline-flex' : 'none';

    // Тема
    widgetEl.classList.remove('theme-dark', 'theme-glass-dark', 'theme-light', 'theme-accent');
    if (clockState.theme === 'light') {
      widgetEl.classList.add('theme-light');
    } else if (clockState.theme === 'accent') {
      widgetEl.classList.add('theme-accent');
    } else {
      widgetEl.classList.add('theme-glass-dark');
    }

    // Размер
    widgetEl.classList.remove('size-compact', 'size-standard', 'size-large');
    if (clockState.fontSize === 'compact') {
      widgetEl.classList.add('size-compact');
    } else if (clockState.fontSize === 'large') {
      widgetEl.classList.add('size-large');
    } else {
      widgetEl.classList.add('size-standard');
    }

    // Формат секунд и даты
    if (secondsWrapEl) {
      secondsWrapEl.style.display = clockState.showSeconds ? 'inline-flex' : 'none';
    }
    if (dateRowEl) {
      dateRowEl.style.display = clockState.showDate ? 'flex' : 'none';
    }

    updateContextMenuLabels();
    updateDateText(new Date());
    reportHitRegion();
  }

  // ==========================================================================
  // Плавное перетаскивание (Pointer Events + requestAnimationFrame)
  // ==========================================================================
  function setupDragging() {
    let onPointerMoveHandler = null;
    let onPointerUpHandler = null;
    const clockJelly = window.WDCJelly
      ? new window.WDCJelly.JellyBody(widgetEl, { stiffness: 205, damping: 11.0, maxStretch: 0.20, maxLag: 14, onSettle: reportHitRegion })
      : null;

    widgetEl.addEventListener('pointerdown', (e) => {
      // Игнорируем нажатия правой кнопкой мыши для перемещения (ПКМ открывает контекстное меню)
      if (e.button !== 0) return;

      isDragging = true;
      hasMoved = false;
      dragStartX = e.clientX;
      dragStartY = e.clientY;

      initialLeft = parseFloat(widgetEl.style.left) || clockState.x || 0;
      initialTop = parseFloat(widgetEl.style.top) || clockState.y || 0;

      try {
        widgetEl.setPointerCapture(e.pointerId);
      } catch (err) {}

      widgetEl.classList.add('is-dragging');

      // Сообщаем хосту C++, что начато перетаскивание виджета
      postToHost({ type: 'dragStart' });

      if (clockJelly) {
        clockJelly.startDrag(e.clientX, e.clientY);
      }

      e.stopPropagation();

      onPointerMoveHandler = (moveEvent) => {
        if (!isDragging) return;

        const dx = moveEvent.clientX - dragStartX;
        const dy = moveEvent.clientY - dragStartY;

        if (Math.abs(dx) > 3 || Math.abs(dy) > 3) {
          hasMoved = true;
        }

        let newX = initialLeft + dx;
        let newY = initialTop + dy;

        // Ограничение координат пределами экрана
        const maxX = Math.max(0, window.innerWidth - widgetEl.offsetWidth - 10);
        const maxY = Math.max(0, window.innerHeight - widgetEl.offsetHeight - 10);

        newX = Math.max(10, Math.min(newX, maxX));
        newY = Math.max(10, Math.min(newY, maxY));

        if (clockJelly) {
          clockJelly.updateDrag(moveEvent.clientX, moveEvent.clientY);
        }

        if (rafId) cancelAnimationFrame(rafId);
        rafId = requestAnimationFrame(() => {
          widgetEl.style.left = `${newX}px`;
          widgetEl.style.top = `${newY}px`;
        });
      };

      onPointerUpHandler = (upEvent) => {
        if (!isDragging) return;
        isDragging = false;

        window.removeEventListener('pointermove', onPointerMoveHandler);
        window.removeEventListener('pointerup', onPointerUpHandler);
        window.removeEventListener('pointercancel', onPointerUpHandler);
        widgetEl.removeEventListener('pointercancel', onPointerUpHandler);

        try {
          if (upEvent && upEvent.pointerId) {
            widgetEl.releasePointerCapture(upEvent.pointerId);
          }
        } catch (err) {}

        widgetEl.classList.remove('is-dragging');

        // Сообщаем хосту C++, что перетаскивание завершено
        postToHost({ type: 'dragEnd' });

        // Желейный отскок при отпускании виджета часов
        if (clockJelly) {
          clockJelly.endDrag();
        }

        // Сохраняем финальные логические координаты (без смещения от jelly transform)
        clockState.x = Math.round(parseFloat(widgetEl.style.left) || clockState.x);
        clockState.y = Math.round(parseFloat(widgetEl.style.top) || clockState.y);

        postToHost({
          type: 'saveWidgetPosition',
          widgetId: 'clock',
          x: clockState.x,
          y: clockState.y
        });

        reportHitRegion();
      };

      widgetEl.addEventListener('pointercancel', onPointerUpHandler);
      window.addEventListener('pointermove', onPointerMoveHandler, { passive: false });
      window.addEventListener('pointerup', onPointerUpHandler);
      window.addEventListener('pointercancel', onPointerUpHandler);
    });

    // Открытие контекстного меню по ПКМ
    widgetEl.addEventListener('contextmenu', (e) => {
      e.preventDefault();
      e.stopPropagation();
      openContextMenu(e.clientX, e.clientY);
    });
  }

  // ==========================================================================
  // Сообщение зоны попадания мыши в C++ хост (setWidgetHitRect)
  // ==========================================================================
  function reportHitRegion() {
    if (!widgetEl) return;
    const dpr = window.devicePixelRatio || 1;
    const rect = widgetEl.getBoundingClientRect();

    let left = rect.left - 4;
    let top = rect.top - 4;
    let right = rect.right + 4;
    let bottom = rect.bottom + 4;

    // Если открыто контекстное меню настроек часов — включаем его область в hit-rect,
    // чтобы все пункты меню (даже ниже виджета) гарантированно были кликабельны
    if (contextMenuEl && contextMenuEl.style.display !== 'none') {
      const mr = contextMenuEl.getBoundingClientRect();
      if (mr.width > 0 && mr.height > 0) {
        left = Math.min(left, mr.left - 6);
        top = Math.min(top, mr.top - 6);
        right = Math.max(right, mr.right + 6);
        bottom = Math.max(bottom, mr.bottom + 6);
      }
    }

    postToHost({
      type: 'setWidgetHitRect',
      widgetId: 'clock',
      visible: clockState.visible,
      x: Math.round(left * dpr),
      y: Math.round(top * dpr),
      w: Math.round((right - left) * dpr),
      h: Math.round((bottom - top) * dpr)
    });

    // Также обновляем общие регионы если доступна глобальная функция
    if (typeof window.updateHitRegionsToHost === 'function') {
      window.updateHitRegionsToHost();
    }
  }

  // ==========================================================================
  // Кастомное контекстное меню настроек
  // ==========================================================================
  function setupContextMenu() {
    if (!contextMenuEl) return;

    // Закрытие при клике мимо
    window.addEventListener('click', (e) => {
      if (contextMenuEl && contextMenuEl.style.display !== 'none') {
        if (!contextMenuEl.contains(e.target)) {
          hideContextMenu();
        }
      }
    });

    window.addEventListener('keydown', (e) => {
      if (e.key === 'Escape') hideContextMenu();
    });

    window.addEventListener('blur', hideContextMenu);

    // 1. Формат 12 / 24
    const btnFormat = document.getElementById('ctx-clock-format');
    if (btnFormat) {
      btnFormat.addEventListener('click', () => {
        clockState.format24 = !clockState.format24;
        saveSettings();
        applyWidgetStyles();
        hideContextMenu();
      });
    }

    // 2. Секунды вкл / выкл
    const btnSeconds = document.getElementById('ctx-clock-seconds');
    if (btnSeconds) {
      btnSeconds.addEventListener('click', () => {
        clockState.showSeconds = !clockState.showSeconds;
        saveSettings();
        applyWidgetStyles();
        hideContextMenu();
      });
    }

    // 3. Дата вкл / выкл
    const btnDate = document.getElementById('ctx-clock-date');
    if (btnDate) {
      btnDate.addEventListener('click', () => {
        clockState.showDate = !clockState.showDate;
        saveSettings();
        applyWidgetStyles();
        hideContextMenu();
      });
    }

    // 4. Язык Русский / English
    const btnLang = document.getElementById('ctx-clock-lang');
    if (btnLang) {
      btnLang.addEventListener('click', () => {
        clockState.lang = (clockState.lang === 'ru') ? 'en' : 'ru';
        saveSettings();
        applyWidgetStyles();
        hideContextMenu();
      });
    }

    // 5. Тема: Тёмное стекло -> Светлое -> Акцент
    const btnTheme = document.getElementById('ctx-clock-theme');
    if (btnTheme) {
      btnTheme.addEventListener('click', () => {
        if (clockState.theme === 'glass-dark') clockState.theme = 'light';
        else if (clockState.theme === 'light') clockState.theme = 'accent';
        else clockState.theme = 'glass-dark';
        saveSettings();
        applyWidgetStyles();
        hideContextMenu();
      });
    }

    // 6. Размер: Standard -> Compact -> Large
    const btnSize = document.getElementById('ctx-clock-size');
    if (btnSize) {
      btnSize.addEventListener('click', () => {
        if (clockState.fontSize === 'standard') clockState.fontSize = 'compact';
        else if (clockState.fontSize === 'compact') clockState.fontSize = 'large';
        else clockState.fontSize = 'standard';
        saveSettings();
        applyWidgetStyles();
        hideContextMenu();
      });
    }

    // 7. Скрыть виджет
    const btnHide = document.getElementById('ctx-clock-hide');
    if (btnHide) {
      btnHide.addEventListener('click', () => {
        hideWidget();
        hideContextMenu();
      });
    }
  }

  function updateContextMenuLabels() {
    const lang = clockState.lang === 'en' ? 'en' : 'ru';
    const loc = localeStrings[lang];

    if (ctxFormatLabel) ctxFormatLabel.textContent = clockState.format24 ? loc.format24 : loc.format12;
    if (ctxSecondsLabel) ctxSecondsLabel.textContent = clockState.showSeconds ? loc.secOn : loc.secOff;
    if (ctxDateLabel) ctxDateLabel.textContent = clockState.showDate ? loc.dateOn : loc.dateOff;
    if (ctxLangLabel) ctxLangLabel.textContent = loc.langLabel;

    if (ctxThemeLabel) {
      if (clockState.theme === 'light') ctxThemeLabel.textContent = loc.themeLight;
      else if (clockState.theme === 'accent') ctxThemeLabel.textContent = loc.themeAccent;
      else ctxThemeLabel.textContent = loc.themeDark;
    }

    if (ctxSizeLabel) {
      if (clockState.fontSize === 'compact') ctxSizeLabel.textContent = loc.sizeCompact;
      else if (clockState.fontSize === 'large') ctxSizeLabel.textContent = loc.sizeLarge;
      else ctxSizeLabel.textContent = loc.sizeStandard;
    }
  }

  function openContextMenu(x, y) {
    if (!contextMenuEl) return;
    updateContextMenuLabels();

    contextMenuEl.style.display = 'block';
    const menuW = contextMenuEl.offsetWidth || 230;
    const menuH = contextMenuEl.offsetHeight || 280;
    const posX = Math.min(window.innerWidth - menuW - 10, Math.max(10, x));
    const posY = Math.min(window.innerHeight - menuH - 10, Math.max(10, y));

    contextMenuEl.style.left = `${posX}px`;
    contextMenuEl.style.top = `${posY}px`;
    reportHitRegion();

    if (window.anime) {
      anime({
        targets: contextMenuEl,
        scale: [0.93, 1],
        opacity: [0, 1],
        duration: 180,
        easing: 'easeOutCubic',
        complete: reportHitRegion
      });
    }
  }

  function hideContextMenu() {
    if (!contextMenuEl || contextMenuEl.style.display === 'none') return;
    contextMenuEl.style.display = 'none';
    reportHitRegion();
  }

  function hideWidget() {
    if (!widgetEl) return;
    clockState.visible = false;
    saveSettings();

    if (window.anime) {
      anime({
        targets: widgetEl,
        scale: 0.85,
        opacity: 0,
        duration: 250,
        easing: 'easeInQuad',
        complete: () => {
          widgetEl.style.display = 'none';
          reportHitRegion();
        }
      });
    } else {
      widgetEl.style.display = 'none';
      reportHitRegion();
    }
  }

  function showWidget() {
    if (!widgetEl) return;
    clockState.visible = true;
    widgetEl.style.display = 'inline-flex';
    saveSettings();

    if (window.anime) {
      anime({
        targets: widgetEl,
        scale: [0.9, 1],
        opacity: [0, 1],
        duration: 300,
        easing: 'easeOutCubic',
        complete: () => {
          reportHitRegion();
        }
      });
    } else {
      reportHitRegion();
    }
  }

  function saveSettings() {
    postToHost({
      type: 'saveWidgetSettings',
      widgetId: 'clock',
      settings: {
        visible: clockState.visible,
        format24: clockState.format24,
        showSeconds: clockState.showSeconds,
        showDate: clockState.showDate,
        lang: clockState.lang,
        theme: clockState.theme,
        fontSize: clockState.fontSize
      }
    });
  }

  // ==========================================================================
  // Слушатель сообщений от C++ WebViewHost
  // ==========================================================================
  function setupHostListeners() {
    if (!isWebView2) return;

    window.chrome.webview.addEventListener('message', (event) => {
      const msg = event.data;
      if (!msg || !msg.type) return;

      switch (msg.type) {
        case 'widgetData':
          if (msg.widgets && msg.widgets.clock) {
            const cw = msg.widgets.clock;
            if (typeof cw.x === 'number') clockState.x = cw.x;
            if (typeof cw.y === 'number') clockState.y = cw.y;
            if (typeof cw.visible === 'boolean') clockState.visible = cw.visible;
            if (typeof cw.format24 === 'boolean') clockState.format24 = cw.format24;
            if (typeof cw.showSeconds === 'boolean') clockState.showSeconds = cw.showSeconds;
            if (typeof cw.showDate === 'boolean') clockState.showDate = cw.showDate;
            if (typeof cw.lang === 'string') clockState.lang = cw.lang;
            if (typeof cw.theme === 'string') clockState.theme = cw.theme;
            if (typeof cw.fontSize === 'string') clockState.fontSize = cw.fontSize;

            applyWidgetStyles();
          }
          break;

        case 'clampWidgetPosition':
          if (msg.widgetId === 'clock') {
            clockState.x = msg.x;
            clockState.y = msg.y;
            if (widgetEl) {
              widgetEl.style.left = `${msg.x}px`;
              widgetEl.style.top = `${msg.y}px`;
              reportHitRegion();
            }
          }
          break;

        case 'clockVisibilityChanged':
          if (typeof msg.visible === 'boolean') {
            if (msg.visible) showWidget();
            else hideWidget();
          }
          break;

        case 'restoreAll':
          clockState.visible = true;
          applyWidgetStyles();
          showWidget();
          break;

        case 'setTheme':
          // Синхронизируем акцентный цвет при смене темы
          if (msg.color) {
            document.documentElement.style.setProperty('--clock-accent', msg.color);
          }
          break;
      }
    });
  }

  // Экспорт глобального API для внешнего вызова (например, из трея или хоткеев)
  window.WDC_ClockWidget = {
    toggleVisibility: () => {
      if (clockState.visible) hideWidget();
      else showWidget();
    },
    show: showWidget,
    hide: hideWidget,
    getState: () => ({ ...clockState }),
    updateSettings: (patch) => {
      if (!patch || typeof patch !== 'object') return;
      const prevVis = clockState.visible;
      Object.assign(clockState, patch);
      saveSettings();
      applyWidgetStyles();
      if (patch.visible !== undefined && patch.visible !== prevVis) {
        if (clockState.visible) showWidget();
        else hideWidget();
      }
    }
  };

  // Автостарт при готовности DOM
  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', initClock);
  } else {
    initClock();
  }

})();
