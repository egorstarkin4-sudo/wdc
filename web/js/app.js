/**
 * WDC (Windows Desktop Customizer) - Frontend Application Logic
 * Author: Sade
 * Integrates with WebView2 Host process via WebMessage API & anime.js
 */

(function () {
  'use strict';

  // Состояние приложения
  let appConfig = {
    settings: { theme: 'auto', blurStrength: 30, gridSize: '3x3', snapToGrid: true },
    folders: []
  };

  let desktopShortcuts = [];
  let currentActiveFolderId = null;
  let currentSlideIndex = 0;
  let isEditingFolder = false;
  let modalTargetFolderId = null;
  let draggedItemIndex = null;
  let activeContextMenuTarget = null;

  // DOM Элементы
  const desktopSurface = document.getElementById('desktop-surface');
  const modalBackdrop = document.getElementById('modal-backdrop');
  const expandedFolderView = document.getElementById('expanded-folder-view');
  const folderTitleText = document.getElementById('folder-title-text');
  const folderTitleInput = document.getElementById('folder-title-input');
  const btnRenameFolder = document.getElementById('btn-rename-folder');
  const btnAddPrograms = document.getElementById('btn-add-programs');
  const btnDeleteFolder = document.getElementById('btn-delete-folder');
  const btnCloseFolder = document.getElementById('btn-close-folder');
  const btnPrevPage = document.getElementById('btn-prev-page');
  const btnNextPage = document.getElementById('btn-next-page');
  const gridSlidesContainer = document.getElementById('grid-slides-container');
  const paginationDots = document.getElementById('pagination-dots');

  // Модальное окно создания / добавления
  const createModal = document.getElementById('create-modal');
  const modalHeading = document.getElementById('modal-heading');
  const inputNewFolderName = document.getElementById('input-new-folder-name');
  const inputSearchShortcuts = document.getElementById('input-search-shortcuts');
  const shortcutsSelectionList = document.getElementById('shortcuts-selection-list');
  const btnBrowseFile = document.getElementById('btn-browse-file');
  const btnModalClose = document.getElementById('btn-modal-close');
  const btnModalCancel = document.getElementById('btn-modal-cancel');
  const btnModalSubmit = document.getElementById('btn-modal-submit');

  // Кастомное модальное окно подтверждения (Confirm Dialog)
  const confirmDialog = document.getElementById('confirm-dialog');
  const confirmDialogTitle = document.getElementById('confirm-dialog-title');
  const confirmDialogMessage = document.getElementById('confirm-dialog-message');
  const btnConfirmOk = document.getElementById('btn-confirm-ok');
  const btnConfirmCancel = document.getElementById('btn-confirm-cancel');
  let activeConfirmCallback = null;

  // Контекстное меню
  const appContextMenu = document.getElementById('app-context-menu');
  const ctxLaunch = document.getElementById('ctx-launch');
  const ctxRunAdmin = document.getElementById('ctx-run-admin');
  const ctxShowExplorer = document.getElementById('ctx-show-explorer');
  const ctxRemoveItem = document.getElementById('ctx-remove-item');

  // Контекстное меню плитки папки на рабочем столе
  const folderTileContextMenu = document.getElementById('folder-tile-context-menu');
  const ctxFolderOpen = document.getElementById('ctx-folder-open');
  const ctxFolderAdd = document.getElementById('ctx-folder-add');
  const ctxFolderSnapGrid = document.getElementById('ctx-folder-snap-grid');
  const ctxFolderSnapGridLabel = document.getElementById('ctx-folder-snap-grid-label');
  const ctxFolderAlignAll = document.getElementById('ctx-folder-align-all');
  const ctxFolderDelete = document.getElementById('ctx-folder-delete');
  let activeFolderContextMenuTarget = null;

  // ==========================================================================
  // Сетка расположения папок на рабочем столе (Snap-to-Grid)
  // ==========================================================================
  const GRID_ORIGIN_X = 28;
  const GRID_ORIGIN_Y = 28;
  const GRID_CELL_X = 124;
  const GRID_CELL_Y = 136;
  let folderGridGhostEl = null;

  function isSnapToGridEnabled() {
    if (!appConfig.settings) appConfig.settings = {};
    if (appConfig.settings.snapToGrid === undefined) {
      appConfig.settings.snapToGrid = true;
    }
    return !!appConfig.settings.snapToGrid;
  }

  function getMaxGridBounds() {
    const maxCol = Math.max(0, Math.floor((window.innerWidth - 110 - GRID_ORIGIN_X) / GRID_CELL_X));
    const maxRow = Math.max(0, Math.floor((window.innerHeight - 130 - GRID_ORIGIN_Y) / GRID_CELL_Y));
    return { maxCol, maxRow };
  }

  function snapToGridCoords(x, y, excludeFolderId = null) {
    const { maxCol, maxRow } = getMaxGridBounds();
    const baseCol = Math.max(0, Math.min(maxCol, Math.round((x - GRID_ORIGIN_X) / GRID_CELL_X)));
    const baseRow = Math.max(0, Math.min(maxRow, Math.round((y - GRID_ORIGIN_Y) / GRID_CELL_Y)));

    const isOccupied = (col, row) => {
      const cx = GRID_ORIGIN_X + col * GRID_CELL_X;
      const cy = GRID_ORIGIN_Y + row * GRID_CELL_Y;
      return (appConfig.folders || []).some(f => {
        if (excludeFolderId && f.id === excludeFolderId) return false;
        return Math.abs((f.x || 0) - cx) < GRID_CELL_X * 0.45 &&
               Math.abs((f.y || 0) - cy) < GRID_CELL_Y * 0.45;
      });
    };

    if (!isOccupied(baseCol, baseRow)) {
      return {
        x: GRID_ORIGIN_X + baseCol * GRID_CELL_X,
        y: GRID_ORIGIN_Y + baseRow * GRID_CELL_Y
      };
    }

    // Поиск ближайшей свободной ячейки по спирали
    for (let radius = 1; radius <= Math.max(maxCol, maxRow) + 2; radius++) {
      for (let dc = -radius; dc <= radius; dc++) {
        for (let dr = -radius; dr <= radius; dr++) {
          if (Math.abs(dc) !== radius && Math.abs(dr) !== radius) continue;
          const c = baseCol + dc;
          const r = baseRow + dr;
          if (c < 0 || r < 0 || c > maxCol || r > maxRow) continue;
          if (!isOccupied(c, r)) {
            return {
              x: GRID_ORIGIN_X + c * GRID_CELL_X,
              y: GRID_ORIGIN_Y + r * GRID_CELL_Y
            };
          }
        }
      }
    }

    return {
      x: GRID_ORIGIN_X + baseCol * GRID_CELL_X,
      y: GRID_ORIGIN_Y + baseRow * GRID_CELL_Y
    };
  }

  function showGridGhost(x, y) {
    if (!folderGridGhostEl) {
      folderGridGhostEl = document.createElement('div');
      folderGridGhostEl.className = 'folder-grid-ghost';
      document.body.appendChild(folderGridGhostEl);
    }
    folderGridGhostEl.style.left = `${x}px`;
    folderGridGhostEl.style.top = `${y}px`;
    folderGridGhostEl.style.display = 'block';
  }

  function hideGridGhost() {
    if (folderGridGhostEl) {
      folderGridGhostEl.style.display = 'none';
    }
  }

  function alignAllFoldersToGrid() {
    if (!appConfig.folders || appConfig.folders.length === 0) return;
    const sorted = [...appConfig.folders].sort((a, b) => {
      const rowA = Math.round(((a.y || 0) - GRID_ORIGIN_Y) / GRID_CELL_Y);
      const rowB = Math.round(((b.y || 0) - GRID_ORIGIN_Y) / GRID_CELL_Y);
      if (rowA !== rowB) return rowA - rowB;
      return (a.x || 0) - (b.x || 0);
    });

    const placed = [];
    const { maxCol, maxRow } = getMaxGridBounds();
    sorted.forEach(folder => {
      const baseCol = Math.max(0, Math.min(maxCol, Math.round(((folder.x || GRID_ORIGIN_X) - GRID_ORIGIN_X) / GRID_CELL_X)));
      const baseRow = Math.max(0, Math.min(maxRow, Math.round(((folder.y || GRID_ORIGIN_Y) - GRID_ORIGIN_Y) / GRID_CELL_Y)));

      const isTaken = (c, r) => placed.some(p => p.col === c && p.row === r);
      let chosen = { col: baseCol, row: baseRow };
      if (isTaken(baseCol, baseRow)) {
        outer: for (let rad = 1; rad <= Math.max(maxCol, maxRow) + 2; rad++) {
          for (let dr = -rad; dr <= rad; dr++) {
            for (let dc = -rad; dc <= rad; dc++) {
              const c = baseCol + dc;
              const r = baseRow + dr;
              if (c < 0 || r < 0 || c > maxCol || r > maxRow) continue;
              if (!isTaken(c, r)) {
                chosen = { col: c, row: r };
                break outer;
              }
            }
          }
        }
      }
      placed.push(chosen);
      folder.x = GRID_ORIGIN_X + chosen.col * GRID_CELL_X;
      folder.y = GRID_ORIGIN_Y + chosen.row * GRID_CELL_Y;
    });

    saveCurrentConfig();
    renderDesktopFolders();
    updateHitRegionsToHost();
  }

  // Флаг связи с C++
  const isWebView2 = window.chrome && window.chrome.webview;

  // КРИТИЧЕСКИ ВАЖНО: глобальная блокировка нативного Drag-and-Drop картинок и ссылок в Chromium
  // Предотвращает вытаскивание картинок ярлыков на рабочий стол при перетаскивании
  window.addEventListener('dragstart', (e) => {
    e.preventDefault();
    return false;
  }, true);
  document.addEventListener('dragstart', (e) => {
    e.preventDefault();
    return false;
  }, true);

  // ==========================================================================
  // WebMessage API: C++ <-> JavaScript мост
  // ==========================================================================

  function postToHost(msg) {
    if (isWebView2) {
      window.chrome.webview.postMessage(msg);
    } else {
      console.log('[WebMessage Mock -> C++]:', msg);
    }
  }

  function setupHostListeners() {
    if (isWebView2) {
      window.chrome.webview.addEventListener('message', (event) => {
        handleHostMessage(event.data);
      });
    } else {
      console.warn('WebView2 не обнаружен, используется режим локальной отладки (mock).');
      setupMockData();
    }
  }

  function handleHostMessage(msg) {
    if (!msg || !msg.type) return;

    switch (msg.type) {
      case 'folders':
        if (msg.data) {
          appConfig = msg.data;
          renderDesktopFolders();
          updateHitRegionsToHost();
        }
        break;

      case 'shortcuts':
        if (Array.isArray(msg.data)) {
          desktopShortcuts = msg.data;
          if (createModal.style.display !== 'none') {
            populateShortcutsList();
          }
        }
        break;

      case 'setTheme':
        if (msg.color && typeof window.applyGlobalTheme === 'function') {
          window.applyGlobalTheme(msg.color);
        }
        break;

      case 'openCreateModal':
        openCreateModalForNewFolder();
        break;

      case 'fileSelected':
        if (msg.item) {
          // Добавляем файл, выбранный пользователем через WinAPI "Обзор..."
          desktopShortcuts.unshift(msg.item);
          populateShortcutsList();
          // Автоматически выбираем его
          const cb = document.querySelector(`input[data-shortcut-id="${msg.item.id}"]`);
          if (cb) {
            cb.checked = true;
            cb.closest('.shortcut-select-row').classList.add('selected');
          }
        }
        break;

      case 'shortcutAdded':
        if (msg.config) {
          appConfig = msg.config;
          renderDesktopFolders();
        }
        if (currentActiveFolderId === msg.folderId) {
          const folder = appConfig.folders.find(f => f.id === currentActiveFolderId);
          if (folder) {
            renderSlides(folder);
            if (msg.item && msg.item.id) {
              const newItemEl = document.querySelector(`.app-item[data-item-id="${msg.item.id}"]`);
              if (newItemEl && window.anime) {
                anime({
                  targets: newItemEl,
                  scale: [0, 1],
                  opacity: [0, 1],
                  duration: 400,
                  easing: 'spring(1, 80, 10, 0)'
                });
              }
            }
          }
        }
        break;
    }
  }

  // Обновление интерактивных регионов окна в C++ для hit-testing (пропуск кликов на рабочий стол)
  // Точный математический расчёт физических координат каждой плитки папки
  function updateHitRegionsToHost() {
    const clockContextMenu = document.getElementById('clock-context-menu');
    const isOverlayOpen = (expandedFolderView.style.display !== 'none') || 
                          (createModal.style.display !== 'none') ||
                          (confirmDialog && confirmDialog.style.display !== 'none') ||
                          (appContextMenu.style.display !== 'none') ||
                          (folderTileContextMenu && folderTileContextMenu.style.display !== 'none') ||
                          (clockContextMenu && clockContextMenu.style.display !== 'none');

    if (isOverlayOpen) {
      postToHost({
        type: 'setHitRegions',
        fullscreen: true,
        regions: []
      });
      return;
    }

    const dpr = window.devicePixelRatio || 1;
    const regions = [];

    // 1. Математический расчёт по координатам конфигурации папок (не зависит от CSS-анимаций)
    (appConfig.folders || []).forEach(f => {
      const posX = (typeof f.x === 'number') ? f.x : 100;
      const posY = (typeof f.y === 'number') ? f.y : 100;
      // Ширина плитки 104px, высота 120px + щедрый буфер 24px вокруг для идеального наведения и Drop
      regions.push({
        x: Math.round((posX - 24) * dpr),
        y: Math.round((posY - 24) * dpr),
        w: Math.round((104 + 48) * dpr),
        h: Math.round((120 + 48) * dpr)
      });
    });

    // 2. Дополнительно проверяем DOM-элементы на случай смещений
    const tiles = document.querySelectorAll('.folder-tile-widget');
    tiles.forEach(tile => {
      const rect = tile.getBoundingClientRect();
      if (rect.width > 0 && rect.height > 0) {
        regions.push({
          x: Math.round((rect.left - 24) * dpr),
          y: Math.round((rect.top - 24) * dpr),
          w: Math.round((rect.width + 48) * dpr),
          h: Math.round((rect.height + 48) * dpr)
        });
      }
    });

    // 3. Интерактивные виджеты (виджет часов)
    const clockWidget = document.getElementById('wdc-clock-widget');
    if (clockWidget && clockWidget.style.display !== 'none') {
      const rect = clockWidget.getBoundingClientRect();
      if (rect.width > 0 && rect.height > 0) {
        regions.push({
          x: Math.round(rect.left * dpr),
          y: Math.round(rect.top * dpr),
          w: Math.round(rect.width * dpr),
          h: Math.round(rect.height * dpr)
        });
      }
    }

    postToHost({
      type: 'setHitRegions',
      fullscreen: false,
      regions: regions
    });
  }

  // Экспортируем для синхронизации виджетов
  window.updateHitRegionsToHost = updateHitRegionsToHost;

  // Сохранение текущей конфигурации в %APPDATA%\WDC\folders.json
  function saveCurrentConfig() {
    postToHost({
      type: 'saveConfig',
      config: appConfig
    });
  }

  // ==========================================================================
  // Отрисовка плиток папок на рабочем столе (Closed Tile Widget)
  // ==========================================================================

  function renderDesktopFolders() {
    desktopSurface.innerHTML = '';

    if (!appConfig.folders || appConfig.folders.length === 0) {
      return;
    }

    appConfig.folders.forEach(folder => {
      const tile = document.createElement('div');
      tile.className = 'folder-tile-widget';
      tile.dataset.folderId = folder.id;
      tile.style.left = `${folder.x || 100}px`;
      tile.style.top = `${folder.y || 100}px`;

      // Стеклянная подложка
      const glass = document.createElement('div');
      glass.className = 'folder-tile-glass';

      // Мини-превью первых 9 иконок (как в iOS/Android папках)
      const items = folder.items || [];
      const previewCount = Math.min(items.length, 9);

      for (let i = 0; i < previewCount; i++) {
        const item = items[i];
        if (item.iconData) {
          const img = document.createElement('img');
          img.className = 'mini-icon-preview';
          img.src = item.iconData;
          img.alt = item.name || '';
          img.draggable = false;
          img.setAttribute('draggable', 'false');
          img.style.pointerEvents = 'none';
          img.addEventListener('dragstart', (e) => e.preventDefault());
          glass.appendChild(img);
        } else {
          const placeholder = document.createElement('div');
          placeholder.className = 'mini-icon-placeholder';
          placeholder.style.pointerEvents = 'none';
          glass.appendChild(placeholder);
        }
      }

      // Если в папке меньше иконок, дополняем полупрозрачными заглушками для красоты сетки
      for (let i = previewCount; i < Math.max(4, Math.min(items.length, 9)); i++) {
        const placeholder = document.createElement('div');
        placeholder.className = 'mini-icon-placeholder';
        placeholder.style.pointerEvents = 'none';
        glass.appendChild(placeholder);
      }

      // Название папки под плиткой
      const label = document.createElement('div');
      label.className = 'folder-tile-label';
      label.textContent = folder.name || 'Папка';

      tile.appendChild(glass);
      tile.appendChild(label);

      // Drag & Drop плитки по рабочему столу (ЛКМ / ПКМ) и открытие папки
      setupTileDragging(tile, folder);

      // Приём перетаскиваемых файлов/ярлыков с рабочего стола Windows (Drop into closed folder)
      tile.addEventListener('dragenter', (e) => {
        e.preventDefault();
        tile.classList.add('drag-over');
      });
      tile.addEventListener('dragover', (e) => {
        e.preventDefault();
        e.dataTransfer.dropEffect = 'copy';
        tile.classList.add('drag-over');
      });
      tile.addEventListener('dragleave', () => {
        tile.classList.remove('drag-over');
      });
      tile.addEventListener('drop', (e) => {
        e.preventDefault();
        tile.classList.remove('drag-over');
        handleDropFilesToFolder(folder.id, e.dataTransfer);
      });

      desktopSurface.appendChild(tile);
    });

    updateHitRegionsToHost();
  }

  // Плавное перетаскивание плиток папок по рабочему столу (Pointer Events + requestAnimationFrame)
  // Идеально поддерживает зажатие как ЛКМ (0), так и ПКМ (2) со 60 FPS GPU-акселерацией
  function setupTileDragging(tileElement, folderData) {
    let startX = 0, startY = 0;
    let initialLeft = 0, initialTop = 0;
    let currentDx = 0, currentDy = 0;
    let isDragging = false;
    let isPressing = false;
    const dragThreshold = 5;
    let rafId = null;
    let startButton = 0;

    const glassEl = tileElement.querySelector('.folder-tile-glass');
    const folderJelly = (glassEl && window.WDCJelly)
      ? new window.WDCJelly.JellyBody(glassEl, { stiffness: 215, damping: 11.5, maxStretch: 0.22, maxLag: 10 })
      : null;

    // Предотвращаем стандартное контекстное меню браузера при ПКМ на плитке папки
    tileElement.addEventListener('contextmenu', (e) => {
      e.preventDefault();
      e.stopPropagation();
    });

    tileElement.addEventListener('pointerdown', (e) => {
      // Поддерживаем зажатие ЛКМ (0) и ПКМ (2)
      if (e.button !== 0 && e.button !== 2) return;
      startButton = e.button;

      e.preventDefault();
      e.stopPropagation();

      hideFolderTileContextMenu();
      hideAppContextMenu();

      startX = e.clientX;
      startY = e.clientY;
      initialLeft = parseFloat(tileElement.style.left) || 0;
      initialTop = parseFloat(tileElement.style.top) || 0;
      currentDx = 0;
      currentDy = 0;
      isDragging = false;
      isPressing = true;
      tileElement.dataset.isDragging = 'false';

      // Сообщаем C++ хосту о начале взаимодействия с элементом
      postToHost({ type: 'dragStart' });

      try {
        tileElement.setPointerCapture(e.pointerId);
      } catch (_) {}

      function onPointerMove(moveEvent) {
        if (!isPressing) return;
        moveEvent.preventDefault();

        const dx = moveEvent.clientX - startX;
        const dy = moveEvent.clientY - startY;
        const dist = Math.hypot(dx, dy);

        // Порог 5px для надёжного отсечения случайного микро-дрожания мыши
        if (!isDragging && dist > dragThreshold) {
          isDragging = true;
          tileElement.dataset.isDragging = 'true';
          tileElement.classList.add('dragging');
          if (folderJelly) {
            folderJelly.startDrag(moveEvent.clientX, moveEvent.clientY);
          }
        }

        if (isDragging) {
          currentDx = dx;
          currentDy = dy;
          if (folderJelly) {
            folderJelly.updateDrag(moveEvent.clientX, moveEvent.clientY);
          }

          if (!rafId) {
            rafId = requestAnimationFrame(() => {
              tileElement.style.transform = `translate3d(${currentDx}px, ${currentDy}px, 0)`;
              if (isSnapToGridEnabled()) {
                const snapped = snapToGridCoords(initialLeft + currentDx, initialTop + currentDy, folderData.id);
                showGridGhost(snapped.x, snapped.y);
              }
              rafId = null;
            });
          }
        }
      }

      function onPointerUp(upEvent) {
        if (!isPressing) return;
        isPressing = false;

        window.removeEventListener('pointermove', onPointerMove);
        window.removeEventListener('pointerup', onPointerUp);
        window.removeEventListener('pointercancel', onPointerUp);
        tileElement.removeEventListener('pointercancel', onPointerUp);

        try {
          if (upEvent && upEvent.pointerId) {
            tileElement.releasePointerCapture(upEvent.pointerId);
          }
        } catch (_) {}

        if (rafId) {
          cancelAnimationFrame(rafId);
          rafId = null;
        }

        const wasDragging = isDragging;
        isDragging = false;

        // Сообщаем хосту C++, что взаимодействие завершено
        postToHost({ type: 'dragEnd' });

        if (wasDragging) {
          if (upEvent) {
            upEvent.preventDefault();
            upEvent.stopPropagation();
          }
          tileElement.classList.remove('dragging');
          hideGridGhost();

          if (folderJelly) {
            folderJelly.endDrag();
          }

          let finalX = initialLeft + currentDx;
          let finalY = initialTop + currentDy;

          if (isSnapToGridEnabled()) {
            const snapped = snapToGridCoords(finalX, finalY, folderData.id);
            finalX = snapped.x;
            finalY = snapped.y;
          } else {
            finalX = Math.max(10, Math.min(window.innerWidth - 110, finalX));
            finalY = Math.max(10, Math.min(window.innerHeight - 130, finalY));
          }

          const dropOffsetX = (initialLeft + currentDx) - finalX;
          const dropOffsetY = (initialTop + currentDy) - finalY;

          tileElement.style.transition = 'none';
          tileElement.style.left = `${finalX}px`;
          tileElement.style.top = `${finalY}px`;
          tileElement.style.transform = `translate3d(${dropOffsetX}px, ${dropOffsetY}px, 0)`;
          void tileElement.offsetWidth;

          tileElement.style.transition = 'transform 0.34s cubic-bezier(0.34, 1.45, 0.64, 1)';
          tileElement.style.transform = 'translate3d(0px, 0px, 0)';

          folderData.x = finalX;
          folderData.y = finalY;

          setTimeout(() => {
            if (tileElement.dataset.isDragging !== 'true') {
              tileElement.style.transition = '';
              tileElement.style.transform = '';
            }
            updateHitRegionsToHost();
          }, 360);

          saveCurrentConfig();
          updateHitRegionsToHost();

          setTimeout(() => {
            tileElement.dataset.isDragging = 'false';
          }, 80);
        } else {
          tileElement.style.transform = '';
          tileElement.dataset.isDragging = 'false';
          // Одиночный клик без перемещения:
          if (startButton === 0) {
            // ЛКМ -> открытие папки
            openFolderView(folderData.id);
          } else if (startButton === 2) {
            // ПКМ -> меню действий с папкой на рабочем столе
            showFolderTileContextMenu(upEvent ? upEvent.clientX : startX, upEvent ? upEvent.clientY : startY, folderData);
          }
        }
      }

      tileElement.addEventListener('pointercancel', onPointerUp);
      window.addEventListener('pointermove', onPointerMove, { passive: false });
      window.addEventListener('pointerup', onPointerUp);
      window.addEventListener('pointercancel', onPointerUp);
    });
  }

  // ==========================================================================
  // Развёрнутая папка (Expanded Folder View) — 3x3 сетка
  // ==========================================================================

  function openFolderView(folderId) {
    const folder = appConfig.folders.find(f => f.id === folderId);
    if (!folder) return;

    currentActiveFolderId = folderId;
    currentSlideIndex = 0;

    folderTitleText.textContent = folder.name;
    folderTitleInput.value = folder.name;
    folderTitleText.style.display = 'block';
    folderTitleInput.style.display = 'none';

    renderSlides(folder);

    // Включаем подложку и развёрнутое окно
    modalBackdrop.classList.add('active');
    expandedFolderView.style.display = 'flex';

    // Сообщаем C++ о переходе в интерактивный fullscreen режим
    postToHost({ type: 'setHitRegions', fullscreen: true, regions: [] });

    // Анимация открытия: scale(0.85 -> 1) + opacity + blur-in, 380ms, cubic-bezier(0.22, 1, 0.36, 1)
    if (window.anime) {
      anime({
        targets: expandedFolderView,
        scale: [0.85, 1],
        opacity: [0, 1],
        duration: 380,
        easing: 'cubicBezier(0.22, 1, 0.36, 1)'
      });

      // Плавное появление иконок текущего слайда
      anime({
        targets: '#grid-slides-container .app-item',
        scale: [0.8, 1],
        opacity: [0, 1],
        delay: anime.stagger(30, { start: 100 }),
        duration: 340,
        easing: 'easeOutCubic'
      });
    } else {
      expandedFolderView.style.opacity = '1';
      expandedFolderView.style.transform = 'scale(1)';
    }
  }

  function closeFolderView() {
    if (expandedFolderView.style.display === 'none') return;

    hideAppContextMenu();
    if (confirmDialog) confirmDialog.style.display = 'none';

    if (window.anime) {
      anime({
        targets: expandedFolderView,
        scale: [1, 0.85],
        opacity: [1, 0],
        duration: 250,
        easing: 'easeInQuad',
        complete: () => {
          expandedFolderView.style.display = 'none';
          modalBackdrop.classList.remove('active');
          currentActiveFolderId = null;
          updateHitRegionsToHost();
        }
      });
    } else {
      expandedFolderView.style.display = 'none';
      modalBackdrop.classList.remove('active');
      currentActiveFolderId = null;
      updateHitRegionsToHost();
    }
  }

  // Отрисовка слайдов 3x3
  function renderSlides(folder) {
    gridSlidesContainer.innerHTML = '';
    const items = folder.items || [];
    const totalPages = Math.max(1, Math.ceil(items.length / 9));

    if (currentSlideIndex >= totalPages) {
      currentSlideIndex = totalPages - 1;
    }

    // Автоматическая высота сетки по числу рядов (чтобы не было пустой дыры снизу)
    const visibleSlots = totalPages > 1 ? 9 : Math.min(9, items.length + 1);
    const rowCount = totalPages > 1 ? 3 : Math.max(1, Math.min(3, Math.ceil(visibleSlots / 3)));
    const gridHeightPx = rowCount === 3 ? 320 : (rowCount * 102 + (rowCount - 1) * 10);
    const gridViewport = document.getElementById('grid-viewport');
    if (gridViewport) {
      gridViewport.style.height = `${gridHeightPx}px`;
    }

    // Создаём слайды (по 9 элементов на страницу)
    for (let page = 0; page < totalPages; page++) {
      const slide = document.createElement('div');
      slide.className = 'grid-slide';
      slide.dataset.page = page;
      slide.style.height = `${gridHeightPx}px`;
      slide.style.gridTemplateRows = `repeat(${rowCount}, 1fr)`;

      // Позиционируем слайды горизонтально
      slide.style.transform = `translateX(${(page - currentSlideIndex) * 320}px)`;
      slide.style.opacity = (page === currentSlideIndex) ? '1' : '0';
      slide.style.pointerEvents = (page === currentSlideIndex) ? 'auto' : 'none';

      const pageItems = items.slice(page * 9, (page + 1) * 9);

      pageItems.forEach((item, slotIndex) => {
        const globalIndex = page * 9 + slotIndex;
        const appEl = createAppElement(item, globalIndex);
        slide.appendChild(appEl);
      });

      // Если элементов меньше 9 и это последний слайд — добавляем слот "Добавить программу"
      if (pageItems.length < 9 && page === totalPages - 1) {
        const addSlot = createAddProgramSlot();
        slide.appendChild(addSlot);
      }

      gridSlidesContainer.appendChild(slide);
    }

    // Обновляем стрелки и точки
    updatePaginationControls(totalPages);
  }

  let activeDragItem = null;
  let wasDraggingItem = false;

  // Обработка брошенных файлов/ярлыков (Windows Desktop / Explorer Drop)
  function handleDropFilesToFolder(folderId, dataTransfer) {
    if (!dataTransfer || !folderId) return;

    if (dataTransfer.files && dataTransfer.files.length > 0) {
      for (let i = 0; i < dataTransfer.files.length; i++) {
        const file = dataTransfer.files[i];
        let targetPath = file.path || '';

        // В Chromium у объекта File отсутствует поле .path из соображений безопасности.
        // Сопоставляем file.name с предварительно просканированными ярлыками рабочего стола
        if (!targetPath && file.name) {
          const fileNameLower = file.name.toLowerCase();
          const fileNameNoExt = fileNameLower.replace(/\.lnk$/i, '').replace(/\.url$/i, '').replace(/\.exe$/i, '');

          const found = (desktopShortcuts || []).find(s => {
            if (!s) return false;
            const sPath = (s.path || '').toLowerCase();
            const sName = (s.name || '').toLowerCase();
            return sPath.endsWith('\\' + fileNameLower) ||
                   sPath.endsWith('/' + fileNameLower) ||
                   sName === fileNameLower ||
                   sName === fileNameNoExt;
          });

          if (found && found.path) {
            targetPath = found.path;
          } else {
            // Если напрямую не найдено, передаем имя файла в C++ для поиска по каталогам Desktop
            targetPath = file.name;
          }
        }

        if (targetPath) {
          postToHost({
            type: 'addShortcutToFolder',
            folderId: folderId,
            path: targetPath
          });
        }
      }
    } else {
      const uri = dataTransfer.getData('text/plain') || dataTransfer.getData('text/uri-list');
      if (uri) {
        let cleanPath = uri.replace(/^file:\/\/\/?/, '').replace(/\//g, '\\');
        postToHost({
          type: 'addShortcutToFolder',
          folderId: folderId,
          path: cleanPath
        });
      }
    }
  }

  // Нажатие клавиши Escape отменяет активное перетаскивание иконки
  window.addEventListener('keydown', (e) => {
    if (e.key === 'Escape' && activeDragItem) {
      activeDragItem.cancel();
    }
  });

  // Создание элемента программы в сетке 3x3
  function createAppElement(item, itemIndex) {
    const el = document.createElement('div');
    el.className = 'app-item';
    el.dataset.itemIndex = itemIndex;
    el.dataset.itemId = item.id || '';
    el.setAttribute('draggable', 'false');

    const iconWrapper = document.createElement('div');
    iconWrapper.className = 'app-icon-wrapper';
    iconWrapper.setAttribute('draggable', 'false');
    iconWrapper.addEventListener('dragstart', (e) => e.preventDefault());

    if (item.iconData) {
      const img = document.createElement('img');
      img.className = 'app-icon-img';
      img.src = item.iconData;
      img.alt = item.name;
      img.setAttribute('draggable', 'false');
      img.addEventListener('dragstart', (e) => e.preventDefault());
      iconWrapper.appendChild(img);
    } else {
      // Резервная системная иконка
      iconWrapper.innerHTML = `
        <svg width="32" height="32" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5">
          <rect x="3" y="3" width="18" height="18" rx="4"></rect>
          <path d="M9 3v18M15 3v18M3 9h18M3 15h18"></path>
        </svg>
      `;
    }

    const label = document.createElement('div');
    label.className = 'app-label';
    label.textContent = item.name || 'Программа';
    label.title = item.name || '';

    el.appendChild(iconWrapper);
    el.appendChild(label);

    // Клик на программу -> запускает приложение с пружинной анимацией (только если не было drag)
    el.addEventListener('click', (e) => {
      e.stopPropagation();
      if (wasDraggingItem) return;
      triggerAppLaunch(item, iconWrapper);
    });

    // Правый клик -> кастомное контекстное меню
    el.addEventListener('contextmenu', (e) => {
      e.preventDefault();
      e.stopPropagation();
      showAppContextMenu(e.clientX, e.clientY, item, itemIndex);
    });

    // Внутрипапочный Drag & Drop (перестановка в сетке 3x3)
    setupAppItemDragAndDrop(el, itemIndex);

    return el;
  }

  // Слот добавления программы (+)
  function createAddProgramSlot() {
    const el = document.createElement('div');
    el.className = 'app-item empty-slot';
    el.title = 'Добавить программы в эту папку';

    const iconWrapper = document.createElement('div');
    iconWrapper.className = 'app-icon-wrapper';
    iconWrapper.innerHTML = `
      <svg width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round">
        <line x1="12" y1="5" x2="12" y2="19"></line>
        <line x1="5" y1="12" x2="19" y2="12"></line>
      </svg>
    `;

    const label = document.createElement('div');
    label.className = 'app-label';
    label.textContent = 'Добавить';

    el.appendChild(iconWrapper);
    el.appendChild(label);

    el.addEventListener('click', (e) => {
      e.stopPropagation();
      openAddProgramsModal(currentActiveFolderId);
    });

    return el;
  }

  // Запуск программы с пружинной анимацией (anime.js spring)
  function triggerAppLaunch(item, iconElement) {
    if (window.anime) {
      anime({
        targets: iconElement,
        scale: [1, 0.94, 1.05, 1],
        duration: 320,
        easing: 'spring(1, 80, 10, 0)'
      });
    }

    postToHost({
      type: 'launchProgram',
      path: item.path || item.target,
      args: item.arguments || '',
      admin: false
    });

    setTimeout(() => {
      closeFolderView();
    }, 90);
  }

  // Drag & Drop перестановка иконок внутри папки (Pointer Events + strict bounding box + swap)
  function setupAppItemDragAndDrop(el, itemIndex) {
    el.setAttribute('draggable', 'false');
    el.addEventListener('dragstart', (e) => e.preventDefault());

    let isPressing = false;
    let isDragging = false;
    let startX = 0, startY = 0;
    let startPointerId = null;
    let currentDx = 0, currentDy = 0;
    let hoveredTargetEl = null;
    let folderRect = null;
    const dragThreshold = 6;

    const cancelDrag = () => {
      if (hoveredTargetEl) {
        hoveredTargetEl.classList.remove('drag-target-hover');
        hoveredTargetEl = null;
      }
      if (isDragging) {
        wasDraggingItem = true;
        setTimeout(() => { wasDraggingItem = false; }, 150);
        if (window.anime) {
          anime({
            targets: el,
            translateX: 0,
            translateY: 0,
            scale: 1,
            duration: 250,
            easing: 'spring(1, 80, 10, 0)',
            complete: () => {
              el.style.transform = '';
              el.classList.remove('is-dragging');
            }
          });
        } else {
          el.style.transform = '';
          el.classList.remove('is-dragging');
        }
      }
      isDragging = false;
      isPressing = false;
      activeDragItem = null;
      try {
        if (startPointerId !== null) el.releasePointerCapture(startPointerId);
      } catch (_) {}
    };

    const onPointerDown = (e) => {
      if (e.button !== 0) return; // Только ЛКМ
      isPressing = true;
      isDragging = false;
      startX = e.clientX;
      startY = e.clientY;
      startPointerId = e.pointerId;
      const gridViewport = document.getElementById('grid-viewport');
      folderRect = gridViewport ? gridViewport.getBoundingClientRect() : expandedFolderView.getBoundingClientRect();
      hoveredTargetEl = null;
      activeDragItem = { el, itemIndex, cancel: cancelDrag };
    };

    const onPointerMove = (e) => {
      if (!isPressing) return;

      const dist = Math.hypot(e.clientX - startX, e.clientY - startY);

      if (!isDragging && dist >= dragThreshold) {
        isDragging = true;
        wasDraggingItem = true;
        try {
          el.setPointerCapture(startPointerId);
        } catch (_) {}
        el.classList.add('is-dragging');
        if (window.anime) {
          anime({ targets: el, scale: 1.08, duration: 150, easing: 'easeOutQuad' });
        }
      }

      if (isDragging) {
        e.preventDefault();

        // Строго зажимаем (clamp) координаты курсора в пределах сетки 3x3 (grid-viewport)
        // Иконка физически не может выйти за пределы сетки и родительской папки!
        const curX = Math.max(folderRect.left + 10, Math.min(e.clientX, folderRect.right - 10));
        const curY = Math.max(folderRect.top + 10, Math.min(e.clientY, folderRect.bottom - 10));

        currentDx = curX - startX;
        currentDy = curY - startY;

        el.style.transform = `translate3d(${currentDx}px, ${currentDy}px, 0) scale(1.08)`;

        // Hit-testing для выявления целевого слота для смены позиции
        const hitElements = document.elementsFromPoint(e.clientX, e.clientY);
        let targetEl = null;

        for (const hit of hitElements) {
          const itemCandidate = hit.closest('.app-item');
          if (itemCandidate && itemCandidate !== el && itemCandidate.dataset.itemIndex !== undefined) {
            targetEl = itemCandidate;
            break;
          }
        }

        if (hoveredTargetEl !== targetEl) {
          if (hoveredTargetEl) hoveredTargetEl.classList.remove('drag-target-hover');
          hoveredTargetEl = targetEl;
          if (hoveredTargetEl) hoveredTargetEl.classList.add('drag-target-hover');
        }
      }
    };

    const onPointerUp = (e) => {
      if (!isPressing) return;
      isPressing = false;
      try {
        if (startPointerId !== null) el.releasePointerCapture(startPointerId);
      } catch (_) {}

      if (isDragging) {
        isDragging = false;
        el.classList.remove('is-dragging');
        wasDraggingItem = true;
        setTimeout(() => { wasDraggingItem = false; }, 150);

        if (hoveredTargetEl) {
          hoveredTargetEl.classList.remove('drag-target-hover');
        }

        // Проверяем, был ли указатель отпущен над другой папкой на рабочем столе (перемещение между папками)
        const hitElements = document.elementsFromPoint(e.clientX, e.clientY);
        let targetTile = null;
        for (const hit of hitElements) {
          const tileCandidate = hit.closest('.folder-tile-widget');
          if (tileCandidate && tileCandidate.dataset.folderId !== currentActiveFolderId) {
            targetTile = tileCandidate;
            break;
          }
        }

        if (targetTile) {
          const targetFolderId = targetTile.dataset.folderId;
          const currentFolder = appConfig.folders.find(f => f.id === currentActiveFolderId);
          const targetFolder = appConfig.folders.find(f => f.id === targetFolderId);

          if (currentFolder && targetFolder && currentFolder.items) {
            const movedItem = currentFolder.items.splice(itemIndex, 1)[0];
            if (movedItem) {
              if (!targetFolder.items) targetFolder.items = [];
              targetFolder.items.push(movedItem);
              saveCurrentConfig();
              renderDesktopFolders();
              renderSlides(currentFolder);
              activeDragItem = null;
              return;
            }
          }
        }

        // Внутрипапочный Swap в сетке 3x3
        if (hoveredTargetEl && hoveredTargetEl.dataset.itemIndex !== undefined) {
          const targetIndex = parseInt(hoveredTargetEl.dataset.itemIndex, 10);
          if (!isNaN(targetIndex) && targetIndex !== itemIndex) {
            const folder = appConfig.folders.find(f => f.id === currentActiveFolderId);
            if (folder && folder.items) {
              const movedItem = folder.items.splice(itemIndex, 1)[0];
              folder.items.splice(targetIndex, 0, movedItem);

              saveCurrentConfig();
              renderSlides(folder);
              renderDesktopFolders();

              const newEl = document.querySelector(`.app-item[data-item-index="${targetIndex}"]`);
              if (newEl && window.anime) {
                anime({
                  targets: newEl,
                  scale: [0.9, 1.06, 1],
                  duration: 260,
                  easing: 'spring(1, 80, 10, 0)'
                });
              }
              activeDragItem = null;
              return;
            }
          }
        }

        // Возврат на место при отсутствии цели
        if (window.anime) {
          anime({
            targets: el,
            translateX: 0,
            translateY: 0,
            scale: 1,
            duration: 250,
            easing: 'spring(1, 80, 10, 0)',
            complete: () => {
              el.style.transform = '';
            }
          });
        } else {
          el.style.transform = '';
        }
        activeDragItem = null;
      }
    };

    el.addEventListener('pointerdown', onPointerDown);
    el.addEventListener('pointermove', onPointerMove);
    el.addEventListener('pointerup', onPointerUp);
    el.addEventListener('pointercancel', cancelDrag);
  }

  // ==========================================================================
  // Пагинация и анимация переключения слайдов (anime.js)
  // ==========================================================================

  function updatePaginationControls(totalPages) {
    // Стрелки появляются ТОЛЬКО если страниц больше 1
    if (totalPages > 1) {
      btnPrevPage.classList.remove('disabled');
      btnNextPage.classList.remove('disabled');
      btnPrevPage.style.display = 'flex';
      btnNextPage.style.display = 'flex';

      btnPrevPage.style.opacity = (currentSlideIndex === 0) ? '0.35' : '1';
      btnNextPage.style.opacity = (currentSlideIndex === totalPages - 1) ? '0.35' : '1';
    } else {
      btnPrevPage.classList.add('disabled');
      btnNextPage.classList.add('disabled');
      btnPrevPage.style.display = 'none';
      btnNextPage.style.display = 'none';
    }

    // Точки индикатора
    paginationDots.innerHTML = '';
    if (totalPages > 1) {
      for (let i = 0; i < totalPages; i++) {
        const dot = document.createElement('div');
        dot.className = `page-dot ${i === currentSlideIndex ? 'active' : ''}`;
        dot.dataset.pageIndex = i;

        dot.addEventListener('click', () => {
          if (i !== currentSlideIndex) {
            goToSlide(i);
          }
        });

        paginationDots.appendChild(dot);
      }
    }
  }

  function goToSlide(newIndex) {
    const slides = document.querySelectorAll('.grid-slide');
    if (slides.length <= 1 || newIndex < 0 || newIndex >= slides.length) return;

    const direction = newIndex > currentSlideIndex ? 1 : -1;
    const oldSlide = slides[currentSlideIndex];
    const newSlide = slides[newIndex];

    currentSlideIndex = newIndex;

    // Анимация переключения слайдов с параллаксом иконок (anime.js)
    if (window.anime) {
      // Старый слайд уезжает
      anime({
        targets: oldSlide,
        translateX: [0, -direction * 320],
        opacity: [1, 0],
        duration: 300,
        easing: 'easeInQuad',
        complete: () => {
          oldSlide.style.pointerEvents = 'none';
        }
      });

      // Новый слайд въезжает
      newSlide.style.pointerEvents = 'auto';
      anime({
        targets: newSlide,
        translateX: [direction * 320, 0],
        opacity: [0, 1],
        duration: 360,
        easing: 'easeOutCubic'
      });

      // Параллакс иконок нового слайда со stagger
      anime({
        targets: newSlide.querySelectorAll('.app-item'),
        translateY: [24, 0],
        opacity: [0, 1],
        delay: anime.stagger(30),
        duration: 320,
        easing: 'easeOutCubic'
      });
    } else {
      slides.forEach((s, idx) => {
        s.style.transform = `translateX(${(idx - currentSlideIndex) * 320}px)`;
        s.style.opacity = (idx === currentSlideIndex) ? '1' : '0';
        s.style.pointerEvents = (idx === currentSlideIndex) ? 'auto' : 'none';
      });
    }

    updatePaginationControls(slides.length);
  }

  btnPrevPage.addEventListener('click', () => {
    if (currentSlideIndex > 0) {
      // Пружинная упругая анимация тактильного отклика (anime.js spring)
      if (window.anime) {
        anime({
          targets: btnPrevPage,
          scale: [1, 0.82, 1.18, 1],
          duration: 320,
          easing: 'spring(1, 80, 10, 0)'
        });
      }
      goToSlide(currentSlideIndex - 1);
    }
  });

  btnNextPage.addEventListener('click', () => {
    const totalPages = Math.ceil((appConfig.folders.find(f => f.id === currentActiveFolderId)?.items?.length || 0) / 9);
    if (currentSlideIndex < totalPages - 1) {
      if (window.anime) {
        anime({
          targets: btnNextPage,
          scale: [1, 0.82, 1.18, 1],
          duration: 320,
          easing: 'spring(1, 80, 10, 0)'
        });
      }
      goToSlide(currentSlideIndex + 1);
    }
  });

  // ==========================================================================
  // Кастомный стеклянный Confirm Dialog (замена window.confirm и MessageBoxW)
  // ==========================================================================

  function showConfirmDialog(options) {
    const { title, message, okText, cancelText, danger = true, onConfirm } = options;

    if (confirmDialogTitle) confirmDialogTitle.textContent = title || 'Подтверждение';
    if (confirmDialogMessage) confirmDialogMessage.textContent = message || '';
    if (btnConfirmOk) btnConfirmOk.textContent = okText || 'OK';
    if (btnConfirmCancel) btnConfirmCancel.textContent = cancelText || 'Отмена';

    activeConfirmCallback = onConfirm || null;

    confirmDialog.style.display = 'flex';

    if (window.anime) {
      anime({
        targets: confirmDialog,
        translateY: [-10, 0],
        scale: [0.96, 1],
        opacity: [0, 1],
        duration: 250,
        easing: 'cubicBezier(0.22, 1, 0.36, 1)'
      });
    } else {
      confirmDialog.style.opacity = '1';
      confirmDialog.style.transform = 'translateY(0) scale(1)';
    }
  }

  function closeConfirmDialog() {
    if (!confirmDialog || confirmDialog.style.display === 'none') return;

    activeConfirmCallback = null;

    if (window.anime) {
      anime({
        targets: confirmDialog,
        translateY: [0, -10],
        scale: [1, 0.96],
        opacity: [1, 0],
        duration: 180,
        easing: 'easeInQuad',
        complete: () => {
          confirmDialog.style.display = 'none';
        }
      });
    } else {
      confirmDialog.style.display = 'none';
    }
  }

  if (btnConfirmOk) {
    btnConfirmOk.addEventListener('click', () => {
      const callback = activeConfirmCallback;
      closeConfirmDialog();
      if (typeof callback === 'function') {
        callback();
      }
    });
  }

  if (btnConfirmCancel) {
    btnConfirmCancel.addEventListener('click', () => {
      closeConfirmDialog();
    });
  }

  // ==========================================================================
  // Переименование и удаление папки
  // ==========================================================================

  function startRenameFolder() {
    isEditingFolder = true;
    folderTitleText.style.display = 'none';
    folderTitleInput.style.display = 'block';
    folderTitleInput.value = folderTitleText.textContent.trim();
    postToHost({ type: 'setTextInputMode', active: true });
    setTimeout(() => {
      folderTitleInput.focus();
      folderTitleInput.select();
    }, 50);
  }

  function finishRenameFolder() {
    if (!isEditingFolder) return;
    isEditingFolder = false;
    postToHost({ type: 'setTextInputMode', active: false });

    const newName = folderTitleInput.value.trim() || 'Папка';
    folderTitleText.textContent = newName;
    folderTitleText.style.display = 'block';
    folderTitleInput.style.display = 'none';

    const folder = appConfig.folders.find(f => f.id === currentActiveFolderId);
    if (folder) {
      folder.name = newName;
      saveCurrentConfig();
      renderDesktopFolders();
    }
  }

  btnRenameFolder.addEventListener('click', startRenameFolder);
  folderTitleText.addEventListener('click', startRenameFolder);
  folderTitleInput.addEventListener('keydown', (e) => {
    e.stopPropagation();
    if (e.key === 'Enter') finishRenameFolder();
    if (e.key === 'Escape') {
      isEditingFolder = false;
      folderTitleInput.style.display = 'none';
      folderTitleText.style.display = 'block';
      postToHost({ type: 'setTextInputMode', active: false });
    }
  });

  // Автоматическая привязка фокуса для всех текстовых полей ввода в приложении
  [inputNewFolderName, inputSearchShortcuts, folderTitleInput].forEach(inp => {
    if (!inp) return;
    inp.addEventListener('pointerdown', () => {
      postToHost({ type: 'setTextInputMode', active: true });
    });
    inp.addEventListener('focus', () => {
      postToHost({ type: 'setTextInputMode', active: true });
    });
    inp.addEventListener('blur', () => {
      setTimeout(() => {
        if (!document.activeElement || !['INPUT', 'TEXTAREA'].includes(document.activeElement.tagName)) {
          postToHost({ type: 'setTextInputMode', active: false });
        }
      }, 150);
    });
    inp.addEventListener('keydown', (e) => {
      e.stopPropagation(); // Исключаем перехват клавиш ввода (Backspace, Delete, пробел) глобальными слушателями
    });
  });

  // Удаление папки — открытие красивого кастомного стеклянного модального окна
  btnDeleteFolder.addEventListener('click', () => {
    const folder = appConfig.folders.find(f => f.id === currentActiveFolderId);
    const folderName = folder ? folder.name : 'папку';

    showConfirmDialog({
      title: 'Удалить папку?',
      message: `Папка «${folderName}» исчезнет с рабочего стола. Файлы и ярлыки на компьютере останутся.`,
      okText: 'Удалить',
      cancelText: 'Отмена',
      danger: true,
      onConfirm: () => {
        appConfig.folders = appConfig.folders.filter(f => f.id !== currentActiveFolderId);
        saveCurrentConfig();
        closeFolderView();
        renderDesktopFolders();
      }
    });
  });

  btnCloseFolder.addEventListener('click', closeFolderView);

  // Приём перетаскиваемых файлов/ярлыков с рабочего стола Windows прямо в открытую папку
  expandedFolderView.addEventListener('dragenter', (e) => {
    e.preventDefault();
    expandedFolderView.classList.add('drag-over');
  });

  expandedFolderView.addEventListener('dragover', (e) => {
    e.preventDefault();
    e.dataTransfer.dropEffect = 'copy';
    expandedFolderView.classList.add('drag-over');
  });

  expandedFolderView.addEventListener('dragleave', () => {
    expandedFolderView.classList.remove('drag-over');
  });

  expandedFolderView.addEventListener('drop', (e) => {
    e.preventDefault();
    expandedFolderView.classList.remove('drag-over');
    if (currentActiveFolderId) {
      handleDropFilesToFolder(currentActiveFolderId, e.dataTransfer);
    }
  });
  modalBackdrop.addEventListener('click', () => {
    if (confirmDialog && confirmDialog.style.display !== 'none') {
      closeConfirmDialog();
      return;
    }
    closeFolderView();
    closeCreateModal();
    hideAppContextMenu();
  });

  // ==========================================================================
  // Модальный диалог "Создать / Редактировать папку"
  // ==========================================================================

  function openCreateModalForNewFolder() {
    modalTargetFolderId = null;
    modalHeading.textContent = 'Новая папка';
    inputNewFolderName.value = '';
    inputSearchShortcuts.value = '';

    openCreateModalCommon();
  }

  function openAddProgramsModal(folderId) {
    modalTargetFolderId = folderId;
    const folder = appConfig.folders.find(f => f.id === folderId);
    modalHeading.textContent = `Добавить программы в «${folder ? folder.name : 'папку'}»`;
    inputNewFolderName.value = folder ? folder.name : '';
    inputSearchShortcuts.value = '';

    openCreateModalCommon();
  }

  function openCreateModalCommon() {
    modalBackdrop.classList.add('active');
    createModal.style.display = 'flex';
    postToHost({ type: 'setHitRegions', fullscreen: true, regions: [] });
    postToHost({ type: 'setTextInputMode', active: true });
    setTimeout(() => {
      inputNewFolderName.focus();
    }, 40);

    // Запрашиваем свежий список ярлыков с рабочего стола
    postToHost({ type: 'getShortcuts' });

    populateShortcutsList();

    if (window.anime) {
      anime({
        targets: createModal,
        scale: [0.92, 1],
        opacity: [0, 1],
        duration: 320,
        easing: 'cubicBezier(0.22, 1, 0.36, 1)'
      });
    } else {
      createModal.style.opacity = '1';
    }
  }

  function closeCreateModal() {
    if (createModal.style.display === 'none') return;
    postToHost({ type: 'setTextInputMode', active: false });

    if (window.anime) {
      anime({
        targets: createModal,
        scale: [1, 0.92],
        opacity: [1, 0],
        duration: 220,
        easing: 'easeInQuad',
        complete: () => {
          createModal.style.display = 'none';
          if (!currentActiveFolderId) {
            modalBackdrop.classList.remove('active');
            updateHitRegionsToHost();
          }
        }
      });
    } else {
      createModal.style.display = 'none';
      if (!currentActiveFolderId) {
        modalBackdrop.classList.remove('active');
        updateHitRegionsToHost();
      }
    }
  }

  // Заполнение списка ярлыков в модальном окне
  function populateShortcutsList() {
    shortcutsSelectionList.innerHTML = '';
    const query = inputSearchShortcuts.value.trim().toLowerCase();

    const filtered = desktopShortcuts.filter(item => {
      if (!query) return true;
      return (item.name && item.name.toLowerCase().includes(query)) ||
             (item.target && item.target.toLowerCase().includes(query));
    });

    if (filtered.length === 0) {
      shortcutsSelectionList.innerHTML = `
        <div style="padding: 16px; text-align: center; color: var(--text-dimmed); font-size: 13px;">
          Ярлыки не найдены. Воспользуйтесь кнопкой «Обзор...» выше.
        </div>
      `;
      return;
    }

    // Если редактируем существующую папку, определяем уже добавленные
    const existingFolder = modalTargetFolderId ? appConfig.folders.find(f => f.id === modalTargetFolderId) : null;
    const existingIds = new Set(existingFolder ? existingFolder.items.map(i => i.path || i.name) : []);

    filtered.forEach(item => {
      const row = document.createElement('div');
      row.className = 'shortcut-select-row';
      const isAlreadyAdded = existingIds.has(item.path || item.name);

      if (isAlreadyAdded) {
        row.classList.add('selected');
      }

      const cb = document.createElement('input');
      cb.type = 'checkbox';
      cb.className = 'shortcut-checkbox';
      cb.dataset.shortcutId = item.id;
      cb.checked = isAlreadyAdded;

      const iconImg = document.createElement('img');
      iconImg.className = 'shortcut-row-icon';
      iconImg.src = item.iconData || '';
      iconImg.alt = item.name;

      const info = document.createElement('div');
      info.className = 'shortcut-row-info';

      const nameDiv = document.createElement('div');
      nameDiv.className = 'shortcut-row-name';
      nameDiv.textContent = item.name;

      const pathDiv = document.createElement('div');
      pathDiv.className = 'shortcut-row-path';
      pathDiv.textContent = item.target || item.path;

      info.appendChild(nameDiv);
      info.appendChild(pathDiv);

      row.appendChild(cb);
      row.appendChild(iconImg);
      row.appendChild(info);

      row.addEventListener('click', (e) => {
        if (e.target !== cb) {
          cb.checked = !cb.checked;
        }
        row.classList.toggle('selected', cb.checked);
      });

      shortcutsSelectionList.appendChild(row);
    });
  }

  inputSearchShortcuts.addEventListener('input', populateShortcutsList);

  // Кнопка "Обзор..." через WinAPI IFileOpenDialog
  btnBrowseFile.addEventListener('click', () => {
    postToHost({ type: 'browseFile' });
  });

  btnModalClose.addEventListener('click', closeCreateModal);
  btnModalCancel.addEventListener('click', closeCreateModal);

  // Сохранение папки из модального окна
  btnModalSubmit.addEventListener('click', () => {
    const folderName = inputNewFolderName.value.trim() || 'Новая папка';

    // Собираем выбранные программы
    const checkedCheckboxes = shortcutsSelectionList.querySelectorAll('.shortcut-checkbox:checked');
    const selectedItems = [];

    checkedCheckboxes.forEach(cb => {
      const id = cb.dataset.shortcutId;
      const shortcut = desktopShortcuts.find(s => s.id === id);
      if (shortcut) {
        selectedItems.push({
          id: shortcut.id,
          name: shortcut.name,
          path: shortcut.path,
          target: shortcut.target,
          iconData: shortcut.iconData,
          arguments: shortcut.arguments || '',
          workingDir: shortcut.workingDir || ''
        });
      }
    });

    if (modalTargetFolderId) {
      // Обновление существующей папки
      const folder = appConfig.folders.find(f => f.id === modalTargetFolderId);
      if (folder) {
        folder.name = folderName;
        // Объединяем программы без дубликатов по пути
        const pathSet = new Set(folder.items.map(i => i.path));
        selectedItems.forEach(newItem => {
          if (!pathSet.has(newItem.path)) {
            folder.items.push(newItem);
            pathSet.add(newItem.path);
          }
        });
      }
    } else {
      // Создание новой папки
      let startX = Math.round(window.innerWidth / 2 - 50 + (Math.random() * 80 - 40));
      let startY = Math.round(window.innerHeight / 2 - 50 + (Math.random() * 80 - 40));
      if (isSnapToGridEnabled()) {
        const snapped = snapToGridCoords(GRID_ORIGIN_X, GRID_ORIGIN_Y);
        startX = snapped.x;
        startY = snapped.y;
      }
      const newFolder = {
        id: 'folder_' + Date.now(),
        name: folderName,
        icon: 'folder',
        x: startX,
        y: startY,
        items: selectedItems
      };
      appConfig.folders.push(newFolder);
    }

    saveCurrentConfig();
    closeCreateModal();
    renderDesktopFolders();

    if (currentActiveFolderId) {
      const activeFolder = appConfig.folders.find(f => f.id === currentActiveFolderId);
      if (activeFolder) {
        renderSlides(activeFolder);
      }
    }
  });

  btnAddPrograms.addEventListener('click', () => {
    openAddProgramsModal(currentActiveFolderId);
  });

  // ==========================================================================
  // Кастомное контекстное меню иконки программы
  // ==========================================================================

  function showAppContextMenu(x, y, item, itemIndex) {
    activeContextMenuTarget = { item, itemIndex };

    appContextMenu.style.left = `${Math.min(window.innerWidth - 220, x)}px`;
    appContextMenu.style.top = `${Math.min(window.innerHeight - 180, y)}px`;
    appContextMenu.style.display = 'block';

    if (window.anime) {
      anime({
        targets: appContextMenu,
        scale: [0.94, 1],
        opacity: [0, 1],
        duration: 180,
        easing: 'easeOutCubic'
      });
    }
  }

  function hideAppContextMenu() {
    appContextMenu.style.display = 'none';
    activeContextMenuTarget = null;
  }

  ctxLaunch.addEventListener('click', () => {
    if (activeContextMenuTarget) {
      postToHost({
        type: 'launchProgram',
        path: activeContextMenuTarget.item.path,
        admin: false
      });
    }
    hideAppContextMenu();
    closeFolderView();
  });

  ctxRunAdmin.addEventListener('click', () => {
    if (activeContextMenuTarget) {
      postToHost({
        type: 'launchProgram',
        path: activeContextMenuTarget.item.path,
        admin: true
      });
    }
    hideAppContextMenu();
    closeFolderView();
  });

  ctxShowExplorer.addEventListener('click', () => {
    if (activeContextMenuTarget) {
      postToHost({
        type: 'openInExplorer',
        path: activeContextMenuTarget.item.path
      });
    }
    hideAppContextMenu();
  });

  ctxRemoveItem.addEventListener('click', () => {
    if (activeContextMenuTarget && currentActiveFolderId) {
      const folder = appConfig.folders.find(f => f.id === currentActiveFolderId);
      if (folder && folder.items) {
        folder.items.splice(activeContextMenuTarget.itemIndex, 1);
        saveCurrentConfig();
        renderSlides(folder);
        renderDesktopFolders();
      }
    }
    hideAppContextMenu();
  });

  window.addEventListener('click', (e) => {
    if (appContextMenu && !appContextMenu.contains(e.target)) {
      hideAppContextMenu();
    }
    if (folderTileContextMenu && !folderTileContextMenu.contains(e.target)) {
      hideFolderTileContextMenu();
    }
  });

  // ==========================================================================
  // Контекстное меню плитки папки на рабочем столе
  // ==========================================================================

  function showFolderTileContextMenu(x, y, folderData) {
    activeFolderContextMenuTarget = folderData;
    hideAppContextMenu();

    if (!folderTileContextMenu) return;
    if (ctxFolderSnapGridLabel) {
      ctxFolderSnapGridLabel.textContent = isSnapToGridEnabled() ? 'Сетка папок: Вкл' : 'Сетка папок: Выкл';
    }
    folderTileContextMenu.style.left = `${Math.min(window.innerWidth - 230, x)}px`;
    folderTileContextMenu.style.top = `${Math.min(window.innerHeight - 250, y)}px`;
    folderTileContextMenu.style.display = 'block';

    updateHitRegionsToHost();

    if (window.anime) {
      anime({
        targets: folderTileContextMenu,
        scale: [0.94, 1],
        opacity: [0, 1],
        duration: 180,
        easing: 'easeOutCubic'
      });
    }
  }

  function hideFolderTileContextMenu() {
    if (!folderTileContextMenu || folderTileContextMenu.style.display === 'none') return;
    folderTileContextMenu.style.display = 'none';
    activeFolderContextMenuTarget = null;
    updateHitRegionsToHost();
  }

  if (ctxFolderOpen) {
    ctxFolderOpen.addEventListener('click', () => {
      const folder = activeFolderContextMenuTarget;
      hideFolderTileContextMenu();
      if (folder) openFolderView(folder.id);
    });
  }

  if (ctxFolderAdd) {
    ctxFolderAdd.addEventListener('click', () => {
      const folder = activeFolderContextMenuTarget;
      hideFolderTileContextMenu();
      if (folder) {
        openFolderView(folder.id);
        openAddProgramsModal(folder.id);
      }
    });
  }

  if (ctxFolderSnapGrid) {
    ctxFolderSnapGrid.addEventListener('click', () => {
      const nextState = !isSnapToGridEnabled();
      appConfig.settings.snapToGrid = nextState;
      hideFolderTileContextMenu();
      saveCurrentConfig();
    });
  }

  if (ctxFolderAlignAll) {
    ctxFolderAlignAll.addEventListener('click', () => {
      hideFolderTileContextMenu();
      alignAllFoldersToGrid();
    });
  }

  if (ctxFolderDelete) {
    ctxFolderDelete.addEventListener('click', () => {
      const folder = activeFolderContextMenuTarget;
      hideFolderTileContextMenu();
      if (folder) {
        openFolderView(folder.id);
        // Показываем диалог подтверждения удаления прямо ПОД МЕНЮ ПАПКИ
        showConfirmDialog({
          title: 'Удалить папку?',
          message: `Папка «${folder.name}» исчезнет с рабочего стола. Файлы и ярлыки на компьютере останутся.`,
          okText: 'Удалить',
          cancelText: 'Отмена',
          danger: true,
          onConfirm: () => {
            appConfig.folders = appConfig.folders.filter(f => f.id !== folder.id);
            saveCurrentConfig();
            closeFolderView();
            renderDesktopFolders();
          }
        });
      }
    });
  }

  // ==========================================================================
  // Тестовые данные для браузерного режима без WebView2
  // ==========================================================================

  function setupMockData() {
    appConfig = {
      version: '1.0.0',
      author: 'Sade',
      settings: { theme: 'auto', blurStrength: 30, gridSize: '3x3' },
      folders: [
        {
          id: 'folder_games',
          name: 'Игры',
          x: 120,
          y: 120,
          items: Array.from({ length: 14 }, (_, i) => ({
            id: `game_${i}`,
            name: `Игра ${i + 1}`,
            path: `C:\\Games\\game_${i}.exe`,
            target: `C:\\Games\\game_${i}.exe`
          }))
        },
        {
          id: 'folder_tools',
          name: 'Инструменты',
          x: 260,
          y: 120,
          items: [
            { id: 'tool_1', name: 'Терминал', path: 'wt.exe' },
            { id: 'tool_2', name: 'Калькулятор', path: 'calc.exe' },
            { id: 'tool_3', name: 'Блокнот', path: 'notepad.exe' }
          ]
        }
      ]
    };

    desktopShortcuts = [
      { id: 'sc_1', name: 'Google Chrome', path: 'C:\\Program Files\\Google\\Chrome\\chrome.exe' },
      { id: 'sc_2', name: 'Visual Studio Code', path: 'C:\\Users\\User\\AppData\\Local\\Programs\\VSCode\\Code.exe' },
      { id: 'sc_3', name: 'Telegram Desktop', path: 'C:\\Users\\User\\AppData\\Roaming\\Telegram\\Telegram.exe' },
      { id: 'sc_4', name: 'Steam', path: 'C:\\Program Files (x86)\\Steam\\steam.exe' },
      { id: 'sc_5', name: 'Discord', path: 'C:\\Users\\User\\AppData\\Local\\Discord\\Update.exe' }
    ];

    renderDesktopFolders();
  }

  // ==========================================================================
  // Инициализация при загрузке страницы
  // ==========================================================================

  window.WDC_Folders = {
    isSnapEnabled: () => isSnapToGridEnabled(),
    setSnapEnabled: (enabled) => {
      if (!appConfig.settings) appConfig.settings = {};
      appConfig.settings.snapToGrid = !!enabled;
      saveCurrentConfig();
    },
    alignAll: () => {
      if (typeof alignAllFoldersToGrid === 'function') {
        alignAllFoldersToGrid();
      }
    },
    openCreateModal: () => {
      openCreateFolderModal();
    }
  };

  window.addEventListener('DOMContentLoaded', () => {
    setupHostListeners();
    // Отправляем сигнал хосту C++, что UI загрузился и готов принимать данные
    postToHost({ type: 'ready' });
    // Предварительно загружаем список ярлыков с рабочего стола для мгновенного Drag & Drop
    postToHost({ type: 'getShortcuts' });
  });

})();
