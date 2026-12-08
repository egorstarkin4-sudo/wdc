/**
 * WDC Dynamic Island - Frontend Logic
 * Author: Sade
 * Integrates with C++ host via WebMessage API & anime.js animations
 */

(function () {
  'use strict';

  // Состояние
  let isExpanded = false;
  let isMediaWidgetVisible = false;
  let activeTab = 'media';
  let isHidden = false;
  let volumePopupTimeout = null;

  let mediaData = {
    title: 'Нет воспроизведения',
    artist: 'WDC Media',
    album: '',
    isPlaying: false,
    hasMedia: false,
    position: 0,
    duration: 0
  };

  let volumeData = {
    volume: 50,
    muted: false
  };

  let timerData = {
    totalSeconds: 300,
    remainingSeconds: 300,
    isRunning: false,
    intervalId: null
  };

  // DOM Элементы
  const islandContainer = document.getElementById('island-container');
  const islandSurface = document.getElementById('island-surface');
  const islandPill = document.getElementById('island-pill');
  const islandExpanded = document.getElementById('island-expanded');
  const islandToast = document.getElementById('island-toast');
  const toastMsg = document.getElementById('toast-msg');

  // Pill элементы
  const pillMediaWaves = document.getElementById('pill-media-waves');
  const pillArtImg = document.getElementById('pill-art-img');
  const pillVolumeIcon = document.getElementById('pill-volume-icon');
  const pillTimerIcon = document.getElementById('pill-timer-icon');
  const pillText = document.getElementById('pill-text');
  const pillMediaBadge = document.getElementById('pill-media-badge');
  const pillExtraText = document.getElementById('pill-extra-text');

  // Медиа элементы
  const mediaArtImg = document.getElementById('media-art-img');
  const mediaTitle = document.getElementById('media-title');
  const mediaArtist = document.getElementById('media-artist');
  const mediaProgressTrack = document.getElementById('media-progress-track');
  const mediaProgressFill = document.getElementById('media-progress-fill');
  const mediaTimeCurr = document.getElementById('media-time-curr');
  const mediaTimeTotal = document.getElementById('media-time-total');
  const btnMediaPlay = document.getElementById('btn-media-play');
  const playIconSvg = document.getElementById('play-icon-svg');
  const playIconPath = document.getElementById('play-icon-path');
  const btnMediaPrev = document.getElementById('btn-media-prev');
  const btnMediaNext = document.getElementById('btn-media-next');

  // Стиль / тема острова
  const styleColorHex = document.getElementById('style-color-hex');
  const colorDots = document.querySelectorAll('.color-dot[data-color]');
  const btnCustomIslandColor = document.getElementById('btn-custom-island-color');
  const islandColorPopover = document.getElementById('island-color-popover');
  const icpSvBox = document.getElementById('icp-sv-box');
  const icpSvThumb = document.getElementById('icp-sv-thumb');
  const icpHueBar = document.getElementById('icp-hue-bar');
  const icpHueThumb = document.getElementById('icp-hue-thumb');
  let isColorPopoverOpen = false;
  let pickerHsv = { h: 211, s: 1, v: 1 };

  // Звук элементы
  const volRange = document.getElementById('vol-range');
  const volTrackFill = document.getElementById('vol-track-fill');
  const volPercentBadge = document.getElementById('vol-percent-badge');
  const btnVolMuteToggle = document.getElementById('btn-vol-mute-toggle');
  const volSpeakerSvg = document.getElementById('vol-speaker-svg');

  // Таймер элементы
  const timerDigits = document.getElementById('timer-digits');
  const btnTimerStart = document.getElementById('btn-timer-start');
  const btnTimerReset = document.getElementById('btn-timer-reset');

  // Отдельный виджет медиа-плеера на рабочем столе
  const mediaWidgetContainer = document.getElementById('media-widget-container');
  const mediaWidgetSurface = document.getElementById('media-widget-surface');
  const mwBtnClose = document.getElementById('mw-btn-close');
  const mwArtImg = document.getElementById('mw-art-img');
  const mwTitle = document.getElementById('mw-title');
  const mwArtist = document.getElementById('mw-artist');
  const mwProgressTrack = document.getElementById('mw-progress-track');
  const mwProgressFill = document.getElementById('mw-progress-fill');
  const mwTimeCurr = document.getElementById('mw-time-curr');
  const mwTimeTotal = document.getElementById('mw-time-total');
  const mwBtnPrev = document.getElementById('mw-btn-prev');
  const mwBtnPlay = document.getElementById('mw-btn-play');
  const mwPlayIconPath = document.getElementById('mw-play-icon-path');
  const mwBtnNext = document.getElementById('mw-btn-next');

  // Табы
  const tabButtons = document.querySelectorAll('.tab-btn');
  const tabPanes = document.querySelectorAll('.tab-pane');
  const btnDetachIsland = document.getElementById('btn-detach-island');
  const btnCollapseIsland = document.getElementById('btn-collapse-island');

  const isWebView2 = window.chrome && window.chrome.webview;

  // ==========================================================================
  // WebMessage Bridge с C++ хостом
  // ==========================================================================

  const MUSIC_VINYL_SVG = 'data:image/svg+xml;utf8,' + encodeURIComponent(
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100" width="100%" height="100%">' +
    '<circle cx="50" cy="50" r="48" fill="#161925" stroke="#333b52" stroke-width="2"/>' +
    '<circle cx="50" cy="50" r="38" fill="none" stroke="#252a3b" stroke-width="1.5" stroke-dasharray="3,3"/>' +
    '<circle cx="50" cy="50" r="28" fill="none" stroke="#252a3b" stroke-width="1.5"/>' +
    '<circle cx="50" cy="50" r="18" fill="#202538" stroke="#3b4461" stroke-width="1.5"/>' +
    '<circle cx="50" cy="50" r="6" fill="#0d0f17"/>' +
    '<path d="M48 37v17a4.5 4.5 0 1 1-3-4.25V41h11v13a4.5 4.5 0 1 1-3-4.25V37H48z" fill="#007AFF"/>' +
    '</svg>'
  );

  // Глобальная блокировка нативного перетаскивания картинок в браузере
  window.addEventListener('dragstart', (e) => {
    e.preventDefault();
    return false;
  }, true);

  // Автоматический локальный тиккер прогресс-бара каждую секунду для плавного хода
  setInterval(() => {
    if (mediaData.isPlaying && !isSeekingTrack && mediaData.duration > 0) {
      if (mediaData.position < mediaData.duration) {
        mediaData.position++;
        const pct = Math.min(100, Math.max(0, (mediaData.position / mediaData.duration) * 100));
        if (mediaProgressFill) mediaProgressFill.style.width = pct + '%';
        if (mediaTimeCurr) mediaTimeCurr.textContent = formatTime(mediaData.position);
        if (mwProgressFill) mwProgressFill.style.width = pct + '%';
        if (mwTimeCurr) mwTimeCurr.textContent = formatTime(mediaData.position);
      }
    }
  }, 1000);

  function postToHost(msg) {
    if (isWebView2) {
      window.chrome.webview.postMessage(msg);
    } else {
      console.log('[WebMessage Mock -> C++ Island]:', msg);
    }
  }

  function setupHostListeners() {
    if (isWebView2) {
      window.chrome.webview.addEventListener('message', (event) => {
        handleHostMessage(event.data);
      });
    }
  }

  function handleHostMessage(msg) {
    if (!msg || !msg.type) return;

    switch (msg.type) {
      case 'widgetData':
        if (msg.widgets && msg.widgets.island) {
          const iw = msg.widgets.island;
          if (typeof iw.x === 'number' && typeof iw.y === 'number') {
            setIslandPosition(iw.x, iw.y);
          }
        }
        if (msg.widgets && msg.widgets.media) {
          const mw = msg.widgets.media;
          if (typeof mw.x === 'number' && typeof mw.y === 'number') {
            setMediaWidgetPosition(mw.x, mw.y);
          }
          if (mw.visible === true) {
            setMediaWidgetVisible(true, true);
          }
        }
        break;

      case 'initData':
        if (typeof msg.volume === 'number') updateVolumeUI(msg.volume, msg.muted);
        if (msg.media) updateMediaUI(msg.media);
        if (typeof msg.capsLock === 'boolean') {
          // Инициализация
        }
        break;

      case 'volumeChanged':
        updateVolumeUI(msg.volume, msg.muted);
        triggerVolumeToastPill(msg.volume, msg.muted);
        break;

      case 'mediaChanged':
        updateMediaUI(msg);
        break;

      case 'mediaPosition':
        if (!isSeekingTrack) {
          if (Date.now() - userJustToggledPlayback > 1400) {
            if (typeof msg.isPlaying === 'boolean' && msg.isPlaying !== mediaData.isPlaying) {
              mediaData.isPlaying = msg.isPlaying;
              updatePlayPauseIcon(mediaData.isPlaying);
            }
          }
          if (typeof msg.duration === 'number' && msg.duration > 0) {
            mediaData.duration = msg.duration;
            if (mediaTimeTotal) mediaTimeTotal.textContent = formatTime(mediaData.duration);
            if (mwTimeTotal) mwTimeTotal.textContent = formatTime(mediaData.duration);
          }
          if (typeof msg.position === 'number') {
            mediaData.position = msg.position;
            lyricsState.basePos = msg.position;
            lyricsState.baseTime = performance.now();
            if (mediaData.duration > 0) {
              const pct = Math.min(100, Math.max(0, (mediaData.position / mediaData.duration) * 100));
              if (mediaProgressFill) mediaProgressFill.style.width = pct + '%';
              if (mwProgressFill) mwProgressFill.style.width = pct + '%';
            }
            if (mediaTimeCurr) mediaTimeCurr.textContent = formatTime(mediaData.position);
            if (mwTimeCurr) mwTimeCurr.textContent = formatTime(mediaData.position);
            if (isLyricsModeActive()) updateLyricsDisplay(false);
          }
        }
        break;

      case 'setTheme':
        if (msg.color) {
          applyIslandTheme(msg.color);
        }
        break;

      case 'capsLockChanged':
        showToast(msg.capsOn ? 'Caps Lock вкл' : 'Caps Lock выкл');
        break;

      case 'visibilityChanged':
        if (typeof msg.visible === 'boolean') {
          setIslandHidden(!msg.visible);
        }
        break;

      case 'restoreAll':
        setIslandHidden(false);
        break;
    }
  }

  // Сообщаем C++ координаты острова для клик-сквозного режима (WM_NCHITTEST)
  // ВАЖНО: Умножаем на window.devicePixelRatio для соответствия физическим пикселям экрана Win32
  function reportHitRegionToHost() {
    if (isHidden) {
      postToHost({ type: 'setIslandHitRect', x: 0, y: 0, w: 0, h: 0 });
      return;
    }

    const dpr = window.devicePixelRatio || 1;
    const rect = islandSurface.getBoundingClientRect();
    let left = rect.left - 6;
    let top = rect.top - 6;
    let right = rect.right + 6;
    let bottom = rect.bottom + 6;

    if (isColorPopoverOpen && islandColorPopover && islandColorPopover.style.display !== 'none') {
      const pr = islandColorPopover.getBoundingClientRect();
      left = Math.min(left, pr.left - 6);
      top = Math.min(top, pr.top - 6);
      right = Math.max(right, pr.right + 6);
      bottom = Math.max(bottom, pr.bottom + 6);
    }

    postToHost({
      type: 'setIslandHitRect',
      x: Math.round(left * dpr),
      y: Math.round(top * dpr),
      w: Math.round((right - left) * dpr),
      h: Math.round((bottom - top) * dpr)
    });
  }

  // ==========================================================================
  // Переключение состояний: Свернуто (Pill) <-> Развернуто (Card)
  // ==========================================================================

  // Желейная физика (Damped Harmonic Oscillator)
  let islandMorpher = null;
  let islandJelly = null;
  let mediaWidgetJelly = null;

  function expandIsland() {
    if (isExpanded) return;
    isExpanded = true;

    islandContainer.classList.remove('state-collapsed');
    islandContainer.classList.add('state-expanded');

    // Плавное скрытие содержимого капсулы
    islandPill.style.display = 'none';
    islandExpanded.style.display = 'flex';
    islandExpanded.style.opacity = '0';

    if (islandMorpher) {
      islandMorpher.morphTo(420, 175, 32, reportHitRegionToHost);
      if (window.anime) {
        anime.remove(islandExpanded);
        anime({
          targets: islandExpanded,
          opacity: [0, 1],
          duration: 220,
          delay: 60,
          easing: 'easeOutCubic'
        });
      } else {
        islandExpanded.style.opacity = '1';
      }
    } else {
      islandSurface.style.width = '420px';
      islandSurface.style.height = '175px';
      islandSurface.style.borderRadius = '32px';
      islandExpanded.style.opacity = '1';
      reportHitRegionToHost();
    }
  }

  function collapseIsland() {
    if (!isExpanded) return;
    closeColorPopover();
    isExpanded = false;

    islandContainer.classList.remove('state-expanded');
    islandContainer.classList.add('state-collapsed');

    if (islandMorpher) {
      islandExpanded.style.display = 'none';
      islandPill.style.display = 'flex';
      islandPill.style.opacity = '0';

      const lyricsActive = isMediaWidgetVisible && mediaData.hasMedia && !timerData.isRunning && !volumePopupTimeout;
      const normalLabel = mediaData.hasMedia ? `${mediaData.artist || 'WDC Media'} - ${mediaData.title || 'Нет воспроизведения'}` : 'WDC Island';
      const collapsedW = lyricsActive
        ? measureLyricPillWidth(lyricsState.lastRenderedText || 'Поиск текста...')
        : measureNormalPillWidth(normalLabel);
      islandContainer.classList.toggle('lyrics-mode', lyricsActive);
      islandMorpher.morphTo(collapsedW, 38, 20, () => {
        reportHitRegionToHost();
        if (isLyricsModeActive()) updateLyricsDisplay(true);
      });
      if (window.anime) {
        anime.remove(islandPill);
        anime({
          targets: islandPill,
          opacity: [0, 1],
          duration: 200,
          delay: 50,
          easing: 'easeOutQuad'
        });
      } else {
        islandPill.style.opacity = '1';
      }
    } else {
      islandExpanded.style.display = 'none';
      islandPill.style.display = 'flex';
      islandSurface.style.width = '220px';
      islandSurface.style.height = '38px';
      islandSurface.style.borderRadius = '20px';
      reportHitRegionToHost();
    }
  }

  function setIslandHidden(hidden) {
    isHidden = hidden;
    if (hidden) {
      collapseIsland();
      islandContainer.classList.add('state-hidden');
    } else {
      islandContainer.classList.remove('state-hidden');
    }
    setTimeout(reportHitRegionToHost, 300);
  }

  // ==========================================================================
  // Медиа-плеер
  // ==========================================================================

  let isSeekingTrack = false;
  let userJustToggledPlayback = 0;

  // ==========================================================================
  // Синхронизированный текст песни (Spotify + Яндекс Музыка) для Dynamic Island
  // ==========================================================================
  const lyricsCache = new Map();
  const lyricsState = {
    trackKey: '',
    loading: false,
    synced: false,
    lines: [],       // [{ time: seconds | null, text: string }]
    activeIndex: -1,
    lastRenderedText: '',
    basePos: 0,
    baseTime: performance.now()
  };

  function cleanTrackSegment(str) {
    if (!str) return '';
    return str
      .replace(/\s*[-—•|]\s*(Яндекс\.?\s*Музыка|Yandex\s*Music|Spotify|YouTube\s*Music).*$/i, '')
      .replace(/\s*[\(\[](feat\.?|ft\.?|prod\.?|official|video|audio|lyrics|explicit|remaster(ed)?|radio edit|slowed|reverb|speed up)[^\)\]]*[\)\]]/gi, '')
      .replace(/\s+/g, ' ')
      .trim();
  }

  function parseLrcLines(lrcText) {
    if (!lrcText || typeof lrcText !== 'string') return [];
    const lines = [];
    const regex = /\[(\d{1,2}):(\d{2})(?:\.(\d{1,3}))?\]/g;
    lrcText.split(/\r?\n/).forEach(rawLine => {
      const timestamps = [];
      let match;
      regex.lastIndex = 0;
      while ((match = regex.exec(rawLine)) !== null) {
        const min = parseInt(match[1], 10) || 0;
        const sec = parseInt(match[2], 10) || 0;
        const fracStr = match[3] || '0';
        const frac = parseInt(fracStr.padEnd(3, '0').slice(0, 3), 10) / 1000;
        timestamps.push(min * 60 + sec + frac);
      }
      const text = rawLine.replace(regex, '').trim();
      if (text && timestamps.length > 0) {
        timestamps.forEach(t => lines.push({ time: t, text }));
      }
    });
    lines.sort((a, b) => a.time - b.time);
    return lines;
  }

  function parsePlainLines(plainText) {
    if (!plainText || typeof plainText !== 'string') return [];
    return plainText
      .split(/\r?\n/)
      .map(l => l.trim())
      .filter(l => l.length > 0 && !/^\[.*\]$/.test(l))
      .map(text => ({ time: null, text }));
  }

  function pickBestLrclibResult(results, targetDuration) {
    if (!Array.isArray(results) || results.length === 0) return null;
    const syncedList = results.filter(r => r && r.syncedLyrics && r.syncedLyrics.trim().length > 0);
    const pool = syncedList.length > 0 ? syncedList : results.filter(r => r && r.plainLyrics && r.plainLyrics.trim().length > 0);
    if (pool.length === 0) return null;

    if (targetDuration > 0) {
      pool.sort((a, b) => {
        const da = typeof a.duration === 'number' ? Math.abs(a.duration - targetDuration) : 9999;
        const db = typeof b.duration === 'number' ? Math.abs(b.duration - targetDuration) : 9999;
        return da - db;
      });
    }
    return pool[0];
  }

  async function fetchTrackLyrics(rawArtist, rawTitle, duration) {
    const artist = cleanTrackSegment(rawArtist);
    const title = cleanTrackSegment(rawTitle);
    const key = `${artist.toLowerCase()}::${title.toLowerCase()}`;
    if (!title || title === 'Нет воспроизведения') return { synced: false, lines: [] };
    if (lyricsCache.has(key)) return lyricsCache.get(key);

    const primaryArtist = artist.split(/[,&×x\/]/i)[0].trim();

    // 1. Точный запрос к LRCLIB (поддерживает треки Spotify и Яндекс Музыки)
    try {
      const params = new URLSearchParams({ track_name: title });
      if (artist) params.set('artist_name', artist);
      if (duration > 0) params.set('duration', String(Math.round(duration)));
      const resp = await fetch(`https://lrclib.net/api/get?${params.toString()}`);
      if (resp.ok) {
        const data = await resp.json();
        if (data && data.syncedLyrics) {
          const parsed = { synced: true, lines: parseLrcLines(data.syncedLyrics) };
          if (parsed.lines.length > 0) {
            lyricsCache.set(key, parsed);
            return parsed;
          }
        }
        if (data && data.plainLyrics) {
          const parsed = { synced: false, lines: parsePlainLines(data.plainLyrics) };
          if (parsed.lines.length > 0) {
            lyricsCache.set(key, parsed);
            return parsed;
          }
        }
      }
    } catch (_) {}

    // 2. Поиск по LRCLIB (полный артист + название, затем основной артист + название)
    const queries = [
      artist ? `${artist} ${title}` : title,
      (primaryArtist && primaryArtist !== artist) ? `${primaryArtist} ${title}` : null
    ].filter(Boolean);

    for (const q of queries) {
      try {
        const resp = await fetch(`https://lrclib.net/api/search?q=${encodeURIComponent(q)}`);
        if (resp.ok) {
          const list = await resp.json();
          const best = pickBestLrclibResult(list, duration);
          if (best) {
            if (best.syncedLyrics) {
              const parsed = { synced: true, lines: parseLrcLines(best.syncedLyrics) };
              if (parsed.lines.length > 0) {
                lyricsCache.set(key, parsed);
                return parsed;
              }
            }
            if (best.plainLyrics) {
              const parsed = { synced: false, lines: parsePlainLines(best.plainLyrics) };
              if (parsed.lines.length > 0) {
                lyricsCache.set(key, parsed);
                return parsed;
              }
            }
          }
        }
      } catch (_) {}
    }

    // 3. Резервный источник lyrics.ovh (обычный текст)
    if (primaryArtist && title) {
      try {
        const resp = await fetch(`https://api.lyrics.ovh/v1/${encodeURIComponent(primaryArtist)}/${encodeURIComponent(title)}`);
        if (resp.ok) {
          const data = await resp.json();
          if (data && data.lyrics) {
            const parsed = { synced: false, lines: parsePlainLines(data.lyrics) };
            if (parsed.lines.length > 0) {
              lyricsCache.set(key, parsed);
              return parsed;
            }
          }
        }
      } catch (_) {}
    }

    const empty = { synced: false, lines: [] };
    lyricsCache.set(key, empty);
    return empty;
  }

  function isLyricsModeActive() {
    return isMediaWidgetVisible && !isExpanded && !timerData.isRunning && !volumePopupTimeout && mediaData.hasMedia;
  }

  // Измерение точной ширины строки текста для динамической подстройки ширины острова
  const lyricMeasureCanvas = document.createElement('canvas');
  const lyricMeasureCtx = lyricMeasureCanvas.getContext('2d');

  function measureLyricPillWidth(text) {
    if (!text) return 150;
    if (lyricMeasureCtx) {
      lyricMeasureCtx.font = '600 12px Inter, -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif';
      const textW = Math.ceil(lyricMeasureCtx.measureText(text).width + text.length * 0.6);
      return Math.max(120, Math.min(520, textW + 52));
    }
    return Math.max(130, Math.min(520, text.length * 8.2 + 52));
  }

  function animatePillLyricText(newText, animate = true, lineSpanSec = 2.0) {
    if (!pillText) return;
    if (lyricsState.lastRenderedText === newText) return;
    lyricsState.lastRenderedText = newText;

    if (window.anime) {
      window.anime.remove(pillText);
      const oldChars = pillText.querySelectorAll('.lyric-char');
      if (oldChars.length) window.anime.remove(oldChars);
    }

    if (animate && window.anime) {
      pillText.textContent = '';
      pillText.style.opacity = '1';
      pillText.style.transform = '';

      const frag = document.createDocumentFragment();
      const chars = Array.from(newText);
      const spans = [];

      for (const ch of chars) {
        const span = document.createElement('span');
        span.className = 'lyric-char';
        span.textContent = ch === ' ' ? '\u00A0' : ch;
        span.style.opacity = '0';
        frag.appendChild(span);
        spans.push(span);
      }
      pillText.appendChild(frag);

      // Измеряем реальную DOM-ширину набранных букв, чтобы текст никогда не обрезался по краям
      if (isLyricsModeActive() && !isExpanded) {
        const domW = Math.ceil(pillText.scrollWidth);
        const fitW = Math.max(120, Math.min(520, Math.max(domW + 48, measureLyricPillWidth(newText))));
        if (islandMorpher) {
          islandMorpher.morphTo(fitW, 38, 20, reportHitRegionToHost);
        } else {
          islandSurface.style.width = `${fitW}px`;
          reportHitRegionToHost();
        }
      }

      // Подстраиваем скорость проявления букв под реальную длительность звучания строки (~65% от времени строки)
      const clampedSpan = Math.max(1.0, Math.min(4.2, lineSpanSec || 2.0));
      const totalRevealMs = Math.max(750, Math.min(2600, clampedSpan * 650));
      const stepDelay = Math.max(22, Math.min(72, Math.round(totalRevealMs / Math.max(1, spans.length))));

      window.anime({
        targets: spans,
        translateY: [7, 0],
        opacity: [0, 1],
        scale: [0.92, 1],
        duration: 580,
        delay: window.anime.stagger(stepDelay),
        easing: 'easeOutQuart'
      });
    } else {
      pillText.textContent = newText;
      pillText.style.opacity = '';
      pillText.style.transform = '';
      if (isLyricsModeActive() && !isExpanded) {
        const domW = Math.ceil(pillText.scrollWidth);
        const fitW = Math.max(120, Math.min(520, Math.max(domW + 48, measureLyricPillWidth(newText))));
        if (islandMorpher) {
          islandMorpher.morphTo(fitW, 38, 20, reportHitRegionToHost);
        } else {
          islandSurface.style.width = `${fitW}px`;
          reportHitRegionToHost();
        }
      }
    }
  }

  function measureNormalPillWidth(text) {
    if (!text) return 180;
    let textW = 0;
    if (pillText && pillText.textContent === text) {
      textW = Math.ceil(pillText.scrollWidth);
    }
    if (lyricMeasureCtx) {
      lyricMeasureCtx.font = '550 11.5px Inter, -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif';
      const canvasW = Math.ceil(lyricMeasureCtx.measureText(text).width + text.length * 0.5);
      textW = Math.max(textW, canvasW);
    } else if (textW === 0) {
      textW = Math.ceil(text.length * 7.8);
    }
    // 102px: левая обложка (24) + правый бейдж (22) + отступы/gap (44) + запас (12)
    return Math.max(160, Math.min(560, textW + 102));
  }

  function fitCollapsedPillWidth(text) {
    if (isExpanded) return;
    const targetW = isLyricsModeActive()
      ? measureLyricPillWidth(text)
      : measureNormalPillWidth(text);
    if (islandMorpher) {
      if (Math.abs(islandMorpher.tw - targetW) > 1) {
        islandMorpher.morphTo(targetW, 38, 20, reportHitRegionToHost);
      }
    } else {
      islandSurface.style.width = `${targetW}px`;
      reportHitRegionToHost();
    }
  }

  function syncLyricsModeLayout() {
    const active = isLyricsModeActive();
    islandContainer.classList.toggle('lyrics-mode', active);

    if (!active && !timerData.isRunning && !volumePopupTimeout) {
      const titleStr = mediaData.title || 'Нет воспроизведения';
      const artistStr = mediaData.artist || 'WDC Media';
      const normalText = mediaData.hasMedia ? `${artistStr} - ${titleStr}` : 'WDC Island';
      lyricsState.lastRenderedText = normalText;
      pillText.textContent = normalText;
      pillText.style.opacity = '';
      pillText.style.transform = '';
      fitCollapsedPillWidth(normalText);
    } else if (active && !isExpanded) {
      fitCollapsedPillWidth(lyricsState.lastRenderedText || 'Поиск текста...');
    }
  }

  function updateLyricsDisplay(forceAnimate = false) {
    if (!isLyricsModeActive()) return;

    if (lyricsState.loading) {
      animatePillLyricText('Поиск текста...', forceAnimate, 1.4);
      return;
    }

    const lines = lyricsState.lines;
    if (!lines || lines.length === 0) {
      const fallback = mediaData.title ? `${mediaData.artist ? mediaData.artist + ' — ' : ''}${mediaData.title}` : 'Нет текста';
      animatePillLyricText(fallback, forceAnimate, 1.8);
      return;
    }

    const elapsed = mediaData.isPlaying ? (performance.now() - lyricsState.baseTime) / 1000 : 0;
    const currentSec = Math.max(0, lyricsState.basePos + elapsed);

    let idx = 0;
    let lineSpanSec = 2.2;
    if (lyricsState.synced) {
      // Компенсация задержки аудиовывода (-0.28с), чтобы текст не опережал вокал
      const lookupTime = Math.max(0, currentSec - 0.28);
      idx = -1;
      for (let i = 0; i < lines.length; i++) {
        if (lines[i].time <= lookupTime) {
          idx = i;
        } else {
          break;
        }
      }
      if (idx < 0) {
        animatePillLyricText('♪  •  •  •', forceAnimate, 1.2);
        return;
      }
      if (idx + 1 < lines.length && lines[idx + 1].time !== null && lines[idx].time !== null) {
        lineSpanSec = Math.max(0.9, lines[idx + 1].time - lines[idx].time);
      }
    } else {
      const dur = mediaData.duration > 0 ? mediaData.duration : 180;
      const ratio = Math.min(0.999, Math.max(0, currentSec / dur));
      idx = Math.floor(ratio * lines.length);
      lineSpanSec = dur / Math.max(1, lines.length);
    }

    if (idx !== lyricsState.activeIndex || forceAnimate) {
      lyricsState.activeIndex = idx;
      animatePillLyricText(lines[idx].text, true, lineSpanSec);
    }
  }

  function requestLyricsForCurrentTrack() {
    const artist = mediaData.artist || '';
    const title = mediaData.title || '';
    const trackKey = `${artist}::${title}`;
    if (!mediaData.hasMedia || !title || title === 'Нет воспроизведения') {
      lyricsState.trackKey = '';
      lyricsState.lines = [];
      lyricsState.synced = false;
      lyricsState.activeIndex = -1;
      syncLyricsModeLayout();
      return;
    }

    if (lyricsState.trackKey === trackKey) {
      syncLyricsModeLayout();
      updateLyricsDisplay(false);
      return;
    }

    lyricsState.trackKey = trackKey;
    lyricsState.loading = true;
    lyricsState.lines = [];
    lyricsState.synced = false;
    lyricsState.activeIndex = -1;
    lyricsState.lastRenderedText = '';

    syncLyricsModeLayout();
    updateLyricsDisplay(true);

    fetchTrackLyrics(artist, title, mediaData.duration).then((result) => {
      if (lyricsState.trackKey !== trackKey) return;
      lyricsState.loading = false;
      lyricsState.synced = result.synced;
      lyricsState.lines = result.lines || [];
      lyricsState.activeIndex = -1;
      updateLyricsDisplay(true);
    });
  }

  // Высокоточный цикл синхронизации строк текста песни (каждые 120мс)
  setInterval(() => {
    if (isLyricsModeActive()) {
      updateLyricsDisplay(false);
    }
  }, 120);

  function updatePlayPauseIcon(isPlaying) {
    if (pillMediaWaves) {
      pillMediaWaves.classList.toggle('playing', !!isPlaying);
    }
    const pathEl = document.getElementById('play-icon-path');
    const mwPathEl = document.getElementById('mw-play-icon-path');
    if (isPlaying) {
      // Музыка играет: показываем иконку Пауза (две вертикальные полосы)
      const pauseD = 'M6 19h4V5H6v14zm8-14v14h4V5h-4z';
      if (pathEl) {
        pathEl.setAttribute('d', pauseD);
      } else if (playIconSvg) {
        playIconSvg.innerHTML = `<path id="play-icon-path" d="${pauseD}"></path>`;
      }
      if (mwPathEl) mwPathEl.setAttribute('d', pauseD);
      if (btnMediaPlay) btnMediaPlay.title = 'Пауза';
      if (mwBtnPlay) mwBtnPlay.title = 'Пауза';
    } else {
      // Музыка на паузе: показываем иконку Play (треугольник воспроизведения)
      const playD = 'M8 5v14l11-7z';
      if (pathEl) {
        pathEl.setAttribute('d', playD);
      } else if (playIconSvg) {
        playIconSvg.innerHTML = `<path id="play-icon-path" d="${playD}"></path>`;
      }
      if (mwPathEl) mwPathEl.setAttribute('d', playD);
      if (btnMediaPlay) btnMediaPlay.title = 'Воспроизведение';
      if (mwBtnPlay) mwBtnPlay.title = 'Воспроизведение';
    }
  }

  // Кэш обложек треков (онлайн-резолвер для Яндекс.Музыки, Spotify и SMTC)
  const coverCache = new Map();

  async function resolveTrackCover(artist, title, fallbackThumb) {
    const key = `${artist || ''} - ${title || ''}`.trim();
    if (!title || key === 'WDC Media - Нет воспроизведения' || title === 'Нет воспроизведения') {
      return fallbackThumb || MUSIC_VINYL_SVG;
    }
    if (coverCache.has(key)) {
      return coverCache.get(key);
    }

    // 1. Поиск оригинальной обложки альбома через открытый API Яндекс.Музыки
    try {
      const q = encodeURIComponent(`${artist} ${title}`);
      const res = await fetch(`https://api.music.yandex.net/search?text=${q}&type=track&page=0`, {
        headers: { 'Accept': 'application/json' }
      });
      if (res.ok) {
        const json = await res.json();
        const tracks = json?.result?.tracks?.results;
        if (tracks && tracks.length > 0) {
          const coverUri = tracks[0].coverUri || tracks[0].albums?.[0]?.coverUri;
          if (coverUri) {
            const url = 'https://' + coverUri.replace('%%', '400x400');
            coverCache.set(key, url);
            return url;
          }
        }
      }
    } catch (_) {}

    // 2. Резервный поиск через открытый iTunes Search API
    try {
      const q = encodeURIComponent(`${artist} ${title}`);
      const res = await fetch(`https://itunes.apple.com/search?term=${q}&entity=song&limit=1`);
      if (res.ok) {
        const json = await res.json();
        if (json.resultCount > 0 && json.results[0].artworkUrl100) {
          const url = json.results[0].artworkUrl100.replace('100x100bb', '400x400bb');
          coverCache.set(key, url);
          return url;
        }
      }
    } catch (_) {}

    // 3. Если онлайн-арт не найден, используем системный thumbnail или виниловый плейсхолдер
    if (fallbackThumb && typeof fallbackThumb === 'string' && fallbackThumb.trim().length > 0) {
      coverCache.set(key, fallbackThumb);
      return fallbackThumb;
    }

    return MUSIC_VINYL_SVG;
  }

  function updateMediaUI(data) {
    const prevIsPlaying = mediaData.isPlaying;
    const withinToggleLock = (Date.now() - userJustToggledPlayback) < 1400;

    mediaData = Object.assign(mediaData, data);

    // Защита от двойного мигания кнопки Play/Pause из-за запоздалого события SMTC
    if (withinToggleLock && typeof data.isPlaying === 'boolean') {
      if (data.isPlaying === prevIsPlaying) {
        // SMTC уже подтвердил новое состояние — снимаем блокировку досрочно
        userJustToggledPlayback = 0;
      } else {
        // Пришло устаревшее состояние до обработки клика — сохраняем оптимистичное
        mediaData.isPlaying = prevIsPlaying;
      }
    }

    const titleStr = mediaData.title || 'Нет воспроизведения';
    const artistStr = mediaData.artist || 'WDC Media';

    mediaTitle.textContent = titleStr;
    mediaArtist.textContent = artistStr;
    if (mwTitle) mwTitle.textContent = titleStr;
    if (mwArtist) mwArtist.textContent = artistStr;

    // Обложка трека (мгновенный показ fallback + асинхронная подгрузка оригинальной обложки альбома)
    if (mediaArtImg) {
      const targetTitle = titleStr;
      const targetArtist = artistStr;

      const initSrc = (data && data.thumbnail && typeof data.thumbnail === 'string' && data.thumbnail.trim().length > 0)
        ? data.thumbnail
        : MUSIC_VINYL_SVG;
      mediaArtImg.src = initSrc;
      if (mwArtImg) mwArtImg.src = initSrc;
      if (pillArtImg) pillArtImg.src = initSrc;

      // Асинхронно разрешаем официальную обложку песни
      resolveTrackCover(targetArtist, targetTitle, data && data.thumbnail).then((resolvedUrl) => {
        if (resolvedUrl && (mediaData.title === targetTitle || !mediaData.title)) {
          mediaArtImg.src = resolvedUrl;
          if (mwArtImg) mwArtImg.src = resolvedUrl;
          if (pillArtImg) pillArtImg.src = resolvedUrl;
        }
      });

      mediaArtImg.onerror = () => {
        mediaArtImg.src = MUSIC_VINYL_SVG;
        if (mwArtImg) mwArtImg.src = MUSIC_VINYL_SVG;
        if (pillArtImg) pillArtImg.src = MUSIC_VINYL_SVG;
      };
    }

    // В свернутом виде
    if (typeof data.position === 'number') {
      lyricsState.basePos = data.position;
      lyricsState.baseTime = performance.now();
    }
    requestLyricsForCurrentTrack();
    if (!timerData.isRunning && !volumePopupTimeout && !isLyricsModeActive()) {
      const normalText = mediaData.hasMedia ? `${artistStr} - ${titleStr}` : 'WDC Island';
      pillText.textContent = normalText;
      fitCollapsedPillWidth(normalText);
    }

    // Иконка Play / Pause
    updatePlayPauseIcon(mediaData.isPlaying);

    // Таймлайн
    if (!isSeekingTrack) {
      if (mediaData.duration > 0) {
        const pct = Math.min(100, Math.max(0, (mediaData.position / mediaData.duration) * 100));
        mediaProgressFill.style.width = `${pct}%`;
        mediaTimeCurr.textContent = formatTime(mediaData.position);
        mediaTimeTotal.textContent = formatTime(mediaData.duration);
        if (mwProgressFill) mwProgressFill.style.width = `${pct}%`;
        if (mwTimeCurr) mwTimeCurr.textContent = formatTime(mediaData.position);
        if (mwTimeTotal) mwTimeTotal.textContent = formatTime(mediaData.duration);
      } else {
        mediaProgressFill.style.width = '0%';
        mediaTimeCurr.textContent = '0:00';
        mediaTimeTotal.textContent = '--:--';
        if (mwProgressFill) mwProgressFill.style.width = '0%';
        if (mwTimeCurr) mwTimeCurr.textContent = '0:00';
        if (mwTimeTotal) mwTimeTotal.textContent = '--:--';
      }
    }
  }

  // Перемотка трека кликом и перетаскиванием по полосе прогресса
  let pendingSeekPos = null;

  function updateSeekVisual(e) {
    if (!mediaProgressTrack || !mediaData.duration || mediaData.duration <= 0) return;
    const rect = mediaProgressTrack.getBoundingClientRect();
    const clickX = Math.max(0, Math.min(e.clientX - rect.left, rect.width));
    const pct = clickX / rect.width;
    const targetPos = Math.round(pct * mediaData.duration);

    mediaProgressFill.style.width = (pct * 100) + '%';
    mediaTimeCurr.textContent = formatTime(targetPos);
    mediaData.position = targetPos;
    pendingSeekPos = targetPos;
  }

  function commitSeek() {
    if (pendingSeekPos !== null) {
      lyricsState.basePos = pendingSeekPos;
      lyricsState.baseTime = performance.now();
      postToHost({ type: 'seekMedia', position: pendingSeekPos });
      pendingSeekPos = null;
      if (isLyricsModeActive()) updateLyricsDisplay(true);
    }
  }

  if (mediaProgressTrack) {
    mediaProgressTrack.addEventListener('pointerdown', (e) => {
      e.stopPropagation();
      isSeekingTrack = true;
      try { mediaProgressTrack.setPointerCapture(e.pointerId); } catch (_) {}
      updateSeekVisual(e);
    });

    mediaProgressTrack.addEventListener('pointermove', (e) => {
      if (isSeekingTrack) {
        updateSeekVisual(e);
      }
    });

    const finishSeek = (e) => {
      if (isSeekingTrack) {
        isSeekingTrack = false;
        try { mediaProgressTrack.releasePointerCapture(e.pointerId); } catch (_) {}
        commitSeek();
      }
    };

    mediaProgressTrack.addEventListener('pointerup', finishSeek);
    mediaProgressTrack.addEventListener('pointercancel', finishSeek);
  }

  btnMediaPlay.addEventListener('click', (e) => {
    e.stopPropagation();
    if (window.anime) anime({ targets: btnMediaPlay, scale: [1, 0.85, 1.15, 1], duration: 280, easing: 'spring(1, 80, 10, 0)' });

    // Мгновенное оптимистичное переключение иконки в интерфейсе плеера
    mediaData.isPlaying = !mediaData.isPlaying;
    userJustToggledPlayback = Date.now();
    updatePlayPauseIcon(mediaData.isPlaying);

    postToHost({ type: 'mediaPlayPause' });
  });

  btnMediaPrev.addEventListener('click', (e) => {
    e.stopPropagation();
    if (window.anime) anime({ targets: btnMediaPrev, scale: [1, 0.85, 1.15, 1], duration: 280, easing: 'spring(1, 80, 10, 0)' });
    postToHost({ type: 'mediaPrev' });
  });

  btnMediaNext.addEventListener('click', (e) => {
    e.stopPropagation();
    if (window.anime) anime({ targets: btnMediaNext, scale: [1, 0.85, 1.15, 1], duration: 280, easing: 'spring(1, 80, 10, 0)' });
    postToHost({ type: 'mediaNext' });
  });

  // ==========================================================================
  // Громкость звука
  // ==========================================================================

  function updateVolumeUI(volume, muted) {
    volumeData.volume = volume;
    volumeData.muted = muted;

    volRange.value = volume;
    volTrackFill.style.width = `${volume}%`;
    volPercentBadge.textContent = muted ? 'MUTE' : `${volume}%`;

    if (muted || volume === 0) {
      volSpeakerSvg.innerHTML = '<polygon points="11 5 6 9 2 9 2 15 6 15 11 19 11 5"></polygon><line x1="23" y1="9" x2="17" y2="15"></line><line x1="17" y1="9" x2="23" y2="15"></line>';
    } else {
      volSpeakerSvg.innerHTML = '<polygon points="11 5 6 9 2 9 2 15 6 15 11 19 11 5"></polygon><path d="M19.07 4.93a10 10 0 0 1 0 14.14M15.54 8.46a5 5 0 0 1 0 7.07"></path>';
    }
  }

  // При изменении громкости колесом или кнопками — кратковременный всплывающий режим в капсуле
  function triggerVolumeToastPill(volume, muted) {
    if (isExpanded) return;

    islandContainer.classList.remove('lyrics-mode');
    pillMediaWaves.style.display = 'none';
    pillTimerIcon.style.display = 'none';
    pillVolumeIcon.style.display = 'flex';
    if (pillMediaBadge) pillMediaBadge.style.display = 'none';

    pillText.textContent = muted ? 'Звук выкл.' : 'Громкость';
    pillExtraText.style.display = 'inline-block';
    pillExtraText.textContent = `${volume}%`;

    clearTimeout(volumePopupTimeout);
    volumePopupTimeout = setTimeout(() => {
      volumePopupTimeout = null;
      pillVolumeIcon.style.display = 'none';
      pillExtraText.style.display = 'none';
      if (pillMediaBadge) pillMediaBadge.style.display = 'flex';

      if (timerData.isRunning) {
        pillTimerIcon.style.display = 'flex';
        pillText.textContent = `Таймер: ${formatTime(timerData.remainingSeconds)}`;
      } else if (isLyricsModeActive()) {
        syncLyricsModeLayout();
        updateLyricsDisplay(true);
      } else {
        pillMediaWaves.style.display = 'flex';
        const normalText = mediaData.hasMedia ? `${mediaData.artist} - ${mediaData.title}` : 'WDC Island';
        pillText.textContent = normalText;
        fitCollapsedPillWidth(normalText);
      }
    }, 2200);
  }

  volRange.addEventListener('input', (e) => {
    const val = parseInt(e.target.value, 10);
    updateVolumeUI(val, false);
    postToHost({ type: 'setVolume', volume: val });
  });

  btnVolMuteToggle.addEventListener('click', (e) => {
    e.stopPropagation();
    postToHost({ type: 'toggleMute' });
  });

  document.querySelectorAll('.vol-preset-btn').forEach(btn => {
    btn.addEventListener('click', (e) => {
      e.stopPropagation();
      const val = parseInt(btn.dataset.val, 10);
      postToHost({ type: 'setVolume', volume: val });
    });
  });

  // Колесо мыши над островом изменяет громкость без открытия
  islandSurface.addEventListener('wheel', (e) => {
    e.preventDefault();
    const delta = e.deltaY < 0 ? 4 : -4;
    postToHost({ type: 'adjustVolume', delta: delta });
  }, { passive: false });

  // ==========================================================================
  // Таймер / Секундомер + звуковой сигнал окончания (Web Audio API)
  // ==========================================================================
  let timerAudioCtx = null;

  function ensureTimerAudioContext() {
    try {
      const AudioCtx = window.AudioContext || window.webkitAudioContext;
      if (!AudioCtx) return null;
      if (!timerAudioCtx) {
        timerAudioCtx = new AudioCtx();
      }
      if (timerAudioCtx.state === 'suspended') {
        timerAudioCtx.resume();
      }
      return timerAudioCtx;
    } catch (_) {
      return null;
    }
  }

  function playTimerAlarmSound() {
    const ctx = ensureTimerAudioContext();
    if (!ctx) return;

    try {
      const now = ctx.currentTime;
      // Приятный мелодичный 2-серийный звонок (как на iOS / macOS)
      const notes = [
        // 1-й аккорд-перезвон
        { freq: 880,    start: 0.00, dur: 0.22, gain: 0.24 }, // A5
        { freq: 1108.7, start: 0.14, dur: 0.24, gain: 0.24 }, // C#6
        { freq: 1318.5, start: 0.28, dur: 0.45, gain: 0.28 }, // E6
        // 2-й аккорд-перезвон
        { freq: 880,    start: 0.85, dur: 0.22, gain: 0.24 }, // A5
        { freq: 1108.7, start: 0.99, dur: 0.24, gain: 0.24 }, // C#6
        { freq: 1318.5, start: 1.13, dur: 0.65, gain: 0.30 }  // E6
      ];

      notes.forEach(n => {
        const osc = ctx.createOscillator();
        const gainNode = ctx.createGain();
        osc.type = 'sine';
        osc.frequency.setValueAtTime(n.freq, now + n.start);

        gainNode.gain.setValueAtTime(0.0001, now + n.start);
        gainNode.gain.exponentialRampToValueAtTime(n.gain, now + n.start + 0.02);
        gainNode.gain.exponentialRampToValueAtTime(0.0001, now + n.start + n.dur);

        osc.connect(gainNode);
        gainNode.connect(ctx.destination);

        osc.start(now + n.start);
        osc.stop(now + n.start + n.dur + 0.05);
      });
    } catch (_) {}
  }

  function updateTimerDisplay() {
    timerDigits.textContent = formatTime(timerData.remainingSeconds);

    if (timerData.isRunning && !isExpanded) {
      pillMediaWaves.style.display = 'none';
      pillVolumeIcon.style.display = 'none';
      pillTimerIcon.style.display = 'flex';
      pillText.textContent = `Таймер: ${formatTime(timerData.remainingSeconds)}`;
    }
  }

  function startTimer() {
    // Разблокируем AudioContext по клику пользователя, чтобы звук гарантированно сработал по окончании
    ensureTimerAudioContext();

    if (timerData.isRunning) {
      // Пауза
      clearInterval(timerData.intervalId);
      timerData.isRunning = false;
      btnTimerStart.textContent = 'Старт';
      btnTimerStart.classList.remove('secondary-btn');
      btnTimerStart.classList.add('primary-btn');
      return;
    }

    if (timerData.remainingSeconds <= 0) {
      timerData.remainingSeconds = timerData.totalSeconds;
    }

    timerData.isRunning = true;
    btnTimerStart.textContent = 'Пауза';
    btnTimerStart.classList.remove('primary-btn');
    btnTimerStart.classList.add('secondary-btn');

    timerData.intervalId = setInterval(() => {
      if (timerData.remainingSeconds > 0) {
        timerData.remainingSeconds--;
        updateTimerDisplay();
      }
      if (timerData.remainingSeconds <= 0) {
        // Время вышло
        clearInterval(timerData.intervalId);
        timerData.isRunning = false;
        btnTimerStart.textContent = 'Старт';
        btnTimerStart.classList.remove('secondary-btn');
        btnTimerStart.classList.add('primary-btn');
        playTimerAlarmSound();
        showToast('Время вышло');
        if (!isExpanded) {
          pillTimerIcon.style.display = 'none';
          pillMediaWaves.style.display = 'flex';
          pillText.textContent = mediaData.hasMedia ? `${mediaData.artist} - ${mediaData.title}` : 'WDC Island';
        }
      }
    }, 1000);

    updateTimerDisplay();
  }

  function resetTimer() {
    clearInterval(timerData.intervalId);
    timerData.isRunning = false;
    timerData.remainingSeconds = timerData.totalSeconds;
    btnTimerStart.textContent = 'Старт';
    btnTimerStart.classList.remove('secondary-btn');
    btnTimerStart.classList.add('primary-btn');
    updateTimerDisplay();

    if (!isExpanded) {
      pillTimerIcon.style.display = 'none';
      pillMediaWaves.style.display = 'flex';
      pillText.textContent = mediaData.hasMedia ? `${mediaData.artist} - ${mediaData.title}` : 'WDC Island';
    }
  }

  btnTimerStart.addEventListener('click', (e) => {
    e.stopPropagation();
    startTimer();
  });

  btnTimerReset.addEventListener('click', (e) => {
    e.stopPropagation();
    resetTimer();
  });

  document.querySelectorAll('.timer-chip').forEach(chip => {
    chip.addEventListener('click', (e) => {
      e.stopPropagation();
      const sec = parseInt(chip.dataset.sec, 10);
      timerData.totalSeconds = sec;
      timerData.remainingSeconds = sec;
      resetTimer();
    });
  });

  // ==========================================================================
  // Вкладки переключения модулей
  // ==========================================================================

  tabButtons.forEach(btn => {
    btn.addEventListener('click', (e) => {
      e.stopPropagation();
      const targetTab = btn.dataset.tab;
      switchTab(targetTab);
    });
  });

  function switchTab(tabId) {
    activeTab = tabId;
    if (tabId !== 'style') closeColorPopover();

    tabButtons.forEach(b => b.classList.toggle('active', b.dataset.tab === tabId));
    tabPanes.forEach(p => p.classList.toggle('active', p.id === `tab-content-${tabId}`));

    if (islandJelly) {
      islandJelly.impulse(0.75, -0.6, 0);
    }

    if (window.anime) {
      anime({
        targets: `#tab-content-${tabId}`,
        opacity: [0, 1],
        translateY: [6, 0],
        duration: 220,
        easing: 'easeOutCubic'
      });
    }
  }

  // ==========================================================================
  // Всплывающие уведомления (Toast)
  // ==========================================================================

  function showToast(text) {
    toastMsg.textContent = text;
    islandToast.style.display = 'flex';

    setTimeout(() => {
      islandToast.style.display = 'none';
    }, 2000);
  }

  // Форматирование секунд в M:SS
  function formatTime(seconds) {
    if (isNaN(seconds) || seconds < 0) return '0:00';
    const m = Math.floor(seconds / 60);
    const s = Math.floor(seconds % 60);
    return `${m}:${s < 10 ? '0' : ''}${s}`;
  }

  // ==========================================================================
  // Кастомизация темы и акцентного цвета острова
  // ==========================================================================

  function hexToRgba(hex, alpha) {
    let c = hex.replace('#', '');
    if (c.length === 3) c = c.split('').map(x => x + x).join('');
    const r = parseInt(c.substring(0, 2), 16) || 0;
    const g = parseInt(c.substring(2, 4), 16) || 0;
    const b = parseInt(c.substring(4, 6), 16) || 0;
    return `rgba(${r}, ${g}, ${b}, ${alpha})`;
  }

  function getContrastTextColor(hex) {
    let c = (hex || '#007AFF').replace('#', '');
    if (c.length === 3) c = c.split('').map(x => x + x).join('');
    const r = parseInt(c.substring(0, 2), 16) || 0;
    const g = parseInt(c.substring(2, 4), 16) || 0;
    const b = parseInt(c.substring(4, 6), 16) || 0;
    // Перцептивная яркость (YIQ): светлая/яркая тема -> чёрный текст, тёмная -> белый текст
    const luminance = (0.299 * r + 0.587 * g + 0.114 * b) / 255;
    return luminance > 0.62 ? '#11141c' : '#ffffff';
  }

  function applyIslandTheme(color) {
    if (!color || typeof color !== 'string') return;
    const glow = hexToRgba(color, 0.45);
    const onAccent = getContrastTextColor(color);
    document.documentElement.style.setProperty('--island-accent', color);
    document.documentElement.style.setProperty('--island-accent-glow', glow);
    document.documentElement.style.setProperty('--island-on-accent', onAccent);
    document.documentElement.style.setProperty('--accent-color', color);
    document.documentElement.style.setProperty('--accent-on-color', onAccent);
    document.documentElement.style.setProperty('--accent-glow', `0 0 18px ${glow}`);
    if (styleColorHex) styleColorHex.textContent = color.toUpperCase();

    if (colorDots) {
      colorDots.forEach(dot => {
        dot.classList.toggle('active', dot.dataset.color.toLowerCase() === color.toLowerCase());
      });
    }

    syncPickerFromHex(color);
  }

  window.applyGlobalTheme = applyIslandTheme;

  function hexToHsv(hex) {
    let c = (hex || '#007AFF').replace('#', '');
    if (c.length === 3) c = c.split('').map(x => x + x).join('');
    const r = (parseInt(c.substring(0, 2), 16) || 0) / 255;
    const g = (parseInt(c.substring(2, 4), 16) || 0) / 255;
    const b = (parseInt(c.substring(4, 6), 16) || 0) / 255;
    const max = Math.max(r, g, b), min = Math.min(r, g, b);
    const d = max - min;
    let h = 0;
    if (d !== 0) {
      if (max === r) h = ((g - b) / d) % 6;
      else if (max === g) h = (b - r) / d + 2;
      else h = (r - g) / d + 4;
      h = Math.round(h * 60);
      if (h < 0) h += 360;
    }
    const s = max === 0 ? 0 : d / max;
    return { h, s, v: max };
  }

  function hsvToHex(h, s, v) {
    const c = v * s;
    const x = c * (1 - Math.abs(((h / 60) % 2) - 1));
    const m = v - c;
    let r = 0, g = 0, b = 0;
    if (h < 60) { r = c; g = x; }
    else if (h < 120) { r = x; g = c; }
    else if (h < 180) { g = c; b = x; }
    else if (h < 240) { g = x; b = c; }
    else if (h < 300) { r = x; b = c; }
    else { r = c; b = x; }
    const toHex = (n) => Math.round((n + m) * 255).toString(16).padStart(2, '0');
    return `#${toHex(r)}${toHex(g)}${toHex(b)}`.toUpperCase();
  }

  function renderColorPickerUI() {
    if (!icpSvBox || !icpSvThumb || !icpHueThumb) return;
    icpSvBox.style.backgroundColor = `hsl(${pickerHsv.h}, 100%, 50%)`;
    icpSvThumb.style.left = `${(pickerHsv.s * 100).toFixed(2)}%`;
    icpSvThumb.style.top = `${((1 - pickerHsv.v) * 100).toFixed(2)}%`;
    icpHueThumb.style.left = `${((pickerHsv.h / 360) * 100).toFixed(2)}%`;
    icpHueThumb.style.background = `hsl(${pickerHsv.h}, 100%, 50%)`;
  }

  function syncPickerFromHex(hex) {
    if (!hex) return;
    const hsv = hexToHsv(hex);
    if (hsv.s > 0.01 && hsv.v > 0.01) {
      pickerHsv.h = hsv.h;
    }
    pickerHsv.s = hsv.s;
    pickerHsv.v = hsv.v;
    renderColorPickerUI();
  }

  function positionColorPopover() {
    if (!islandColorPopover || !btnCustomIslandColor) return;
    const br = btnCustomIslandColor.getBoundingClientRect();
    const popW = 224;
    const popH = 171;
    let left = Math.round(br.right - popW);
    let top = Math.round(br.bottom + 10);
    left = Math.max(10, Math.min(window.innerWidth - popW - 10, left));
    if (top + popH > window.innerHeight - 10) {
      top = Math.max(10, Math.round(br.top - popH - 10));
    }
    islandColorPopover.style.left = `${left}px`;
    islandColorPopover.style.top = `${top}px`;
  }

  function openColorPopover() {
    if (!islandColorPopover) return;
    isColorPopoverOpen = true;
    islandColorPopover.style.display = 'flex';
    renderColorPickerUI();
    positionColorPopover();
    reportHitRegionToHost();
  }

  function closeColorPopover() {
    if (!isColorPopoverOpen) return;
    isColorPopoverOpen = false;
    if (islandColorPopover) {
      islandColorPopover.style.display = 'none';
    }
    reportHitRegionToHost();
  }

  if (colorDots) {
    colorDots.forEach(dot => {
      dot.addEventListener('click', (e) => {
        e.stopPropagation();
        closeColorPopover();
        const color = dot.dataset.color;
        applyIslandTheme(color);
        postToHost({ type: 'setIslandThemeColor', color: color });
      });
    });
  }

  let colorDebounceTimer = null;
  function commitPickerColor(immediate = false) {
    const color = hsvToHex(pickerHsv.h, pickerHsv.s, pickerHsv.v);
    applyIslandTheme(color);
    clearTimeout(colorDebounceTimer);
    if (immediate) {
      postToHost({ type: 'setIslandThemeColor', color: color });
    } else {
      colorDebounceTimer = setTimeout(() => {
        postToHost({ type: 'setIslandThemeColor', color: color });
      }, 120);
    }
  }

  if (btnCustomIslandColor) {
    btnCustomIslandColor.addEventListener('click', (e) => {
      e.stopPropagation();
      if (isColorPopoverOpen) {
        closeColorPopover();
      } else {
        openColorPopover();
      }
    });
  }

  if (icpSvBox) {
    const updateSvFromEvent = (evt) => {
      const r = icpSvBox.getBoundingClientRect();
      pickerHsv.s = Math.max(0, Math.min(1, (evt.clientX - r.left) / r.width));
      pickerHsv.v = Math.max(0, Math.min(1, 1 - (evt.clientY - r.top) / r.height));
      renderColorPickerUI();
      commitPickerColor(false);
    };
    icpSvBox.addEventListener('pointerdown', (e) => {
      e.stopPropagation();
      e.preventDefault();
      updateSvFromEvent(e);
      const onMove = (me) => updateSvFromEvent(me);
      const onUp = () => {
        commitPickerColor(true);
        window.removeEventListener('pointermove', onMove);
        window.removeEventListener('pointerup', onUp);
      };
      window.addEventListener('pointermove', onMove);
      window.addEventListener('pointerup', onUp);
    });
  }

  if (icpHueBar) {
    const updateHueFromEvent = (evt) => {
      const r = icpHueBar.getBoundingClientRect();
      const pct = Math.max(0, Math.min(1, (evt.clientX - r.left) / r.width));
      pickerHsv.h = Math.round(pct * 359);
      renderColorPickerUI();
      commitPickerColor(false);
    };
    icpHueBar.addEventListener('pointerdown', (e) => {
      e.stopPropagation();
      e.preventDefault();
      updateHueFromEvent(e);
      const onMove = (me) => updateHueFromEvent(me);
      const onUp = () => {
        commitPickerColor(true);
        window.removeEventListener('pointermove', onMove);
        window.removeEventListener('pointerup', onUp);
      };
      window.addEventListener('pointermove', onMove);
      window.addEventListener('pointerup', onUp);
    });
  }

  window.addEventListener('pointerdown', (e) => {
    if (!isColorPopoverOpen) return;
    if (islandColorPopover && islandColorPopover.contains(e.target)) return;
    if (btnCustomIslandColor && btnCustomIslandColor.contains(e.target)) return;
    closeColorPopover();
  });

  // ==========================================================================
  // Позиционирование и перетаскивание Dynamic Island
  // ==========================================================================
  let islandPos = { x: -1, y: 10 }; // x = центр по горизонтали (-1 означает центр экрана сверху)
  let isDraggingIsland = false;
  let dragIslandStartX = 0;
  let dragIslandStartY = 0;
  let initialIslandCenterX = 0;
  let initialIslandTop = 0;
  let islandDragMoved = false;

  function setIslandPosition(centerX, y) {
    if (centerX < 0) {
      // Сброс позиции: по центру сверху рабочего стола
      islandPos.x = -1;
      islandPos.y = 10;
      islandContainer.classList.remove('custom-pos');
      islandContainer.style.removeProperty('--island-center-x');
      islandContainer.style.removeProperty('--island-top');
    } else {
      islandPos.x = centerX;
      islandPos.y = y;
      islandContainer.classList.add('custom-pos');
      islandContainer.style.setProperty('--island-center-x', `${centerX}px`);
      islandContainer.style.setProperty('--island-top', `${y}px`);
    }
    reportHitRegionToHost();
  }

  function setupIslandDragging() {
    let onPointerMove = null;
    let onPointerUp = null;

    islandSurface.addEventListener('pointerdown', (e) => {
      // Игнорируем нажатия на интерактивные элементы управления
      if (e.button !== 0) return;
      if (e.target.closest('button, input, .tab-btn, .media-progress-track, .slider-box, .app-control-btn, .track-control-btn, .color-dot')) {
        return;
      }

      isDraggingIsland = true;
      islandDragMoved = false;
      dragIslandStartX = e.clientX;
      dragIslandStartY = e.clientY;

      const rect = islandSurface.getBoundingClientRect();
      initialIslandCenterX = rect.left + rect.width / 2;
      initialIslandTop = rect.top;

      try {
        islandSurface.setPointerCapture(e.pointerId);
      } catch (_) {}

      onPointerMove = (moveEvt) => {
        if (!isDraggingIsland) return;
        const dx = moveEvt.clientX - dragIslandStartX;
        const dy = moveEvt.clientY - dragIslandStartY;

        if (Math.hypot(dx, dy) > 5) {
          if (!islandDragMoved) {
            islandDragMoved = true;
            islandSurface.classList.add('is-dragging');
            postToHost({ type: 'dragStart' });
            if (islandJelly) {
              islandJelly.startDrag(moveEvt.clientX, moveEvt.clientY);
            }
          }

          let curCenterX = initialIslandCenterX + dx;
          let curY = initialIslandTop + dy;

          const sRect = islandSurface.getBoundingClientRect();
          const halfW = sRect.width / 2;
          const minCenterX = halfW + 10;
          const maxCenterX = Math.max(minCenterX, window.innerWidth - halfW - 10);
          const maxY = Math.max(0, window.innerHeight - sRect.height - 10);

          curCenterX = Math.max(minCenterX, Math.min(curCenterX, maxCenterX));
          curY = Math.max(5, Math.min(curY, maxY));

          if (islandJelly) {
            islandJelly.updateDrag(moveEvt.clientX, moveEvt.clientY);
          }

          setIslandPosition(curCenterX, curY);
        }
      };

      onPointerUp = (upEvt) => {
        if (!isDraggingIsland) return;
        isDraggingIsland = false;

        window.removeEventListener('pointermove', onPointerMove);
        window.removeEventListener('pointerup', onPointerUp);
        window.removeEventListener('pointercancel', onPointerUp);
        islandSurface.removeEventListener('pointercancel', onPointerUp);

        try {
          if (upEvt && upEvt.pointerId) {
            islandSurface.releasePointerCapture(upEvt.pointerId);
          }
        } catch (_) {}

        if (islandDragMoved) {
          islandSurface.classList.remove('is-dragging');
          postToHost({ type: 'dragEnd' });

          if (islandJelly) {
            islandJelly.endDrag();
          }

          // Берём логическую позицию (без lag/transform), чтобы не было сдвига при сохранении
          islandPos.x = Math.round(islandPos.x);
          islandPos.y = Math.round(islandPos.y);

          postToHost({
            type: 'saveWidgetPosition',
            widgetId: 'island',
            x: islandPos.x,
            y: islandPos.y
          });
        } else {
          // Обычный клик без перемещения -> открытие/закрытие острова
          if (!isExpanded) {
            expandIsland();
          }
        }
      };

      islandSurface.addEventListener('pointercancel', onPointerUp);
      window.addEventListener('pointermove', onPointerMove, { passive: false });
      window.addEventListener('pointerup', onPointerUp);
      window.addEventListener('pointercancel', onPointerUp);
    });

    // Двойной клик возвращает остров на стандартную позицию (по центру сверху)
    islandSurface.addEventListener('dblclick', (e) => {
      if (e.target.closest('button, input, .tab-btn, .media-progress-track')) return;
      setIslandPosition(-1, 10);
      postToHost({
        type: 'saveWidgetPosition',
        widgetId: 'island',
        x: -1,
        y: 10
      });
      showToast('Остров по центру');
    });
  }

  // ==========================================================================
  // Отдельный перетаскиваемый виджет медиа-плеера (Standalone Media Widget)
  // ==========================================================================
  let mediaWidgetPos = { x: 40, y: 220 };

  function reportMediaWidgetHitRect() {
    if (!mediaWidgetContainer || !mediaWidgetSurface || !isMediaWidgetVisible) {
      postToHost({ type: 'setWidgetHitRect', widgetId: 'media', visible: false, x: 0, y: 0, w: 0, h: 0 });
      return;
    }
    const dpr = window.devicePixelRatio || 1;
    const rect = mediaWidgetSurface.getBoundingClientRect();
    postToHost({
      type: 'setWidgetHitRect',
      widgetId: 'media',
      visible: true,
      x: Math.round((rect.left - 4) * dpr),
      y: Math.round((rect.top - 4) * dpr),
      w: Math.round((rect.width + 8) * dpr),
      h: Math.round((rect.height + 8) * dpr)
    });
  }

  function setMediaWidgetPosition(x, y) {
    if (!mediaWidgetContainer) return;
    mediaWidgetPos.x = Math.max(10, Math.min(window.innerWidth - 330, Math.round(x)));
    mediaWidgetPos.y = Math.max(10, Math.min(window.innerHeight - 124, Math.round(y)));
    mediaWidgetContainer.style.left = `${mediaWidgetPos.x}px`;
    mediaWidgetContainer.style.top = `${mediaWidgetPos.y}px`;
    if (isMediaWidgetVisible) {
      reportMediaWidgetHitRect();
    }
  }

  function setMediaWidgetVisible(visible, skipSave = false) {
    isMediaWidgetVisible = !!visible;
    if (btnDetachIsland) {
      btnDetachIsland.classList.toggle('active-pin', isMediaWidgetVisible);
      btnDetachIsland.title = isMediaWidgetVisible
        ? 'Скрыть отдельный медиа-виджет'
        : 'Достать отдельный медиа-виджет на рабочий стол';
    }
    if (!mediaWidgetContainer) return;

    if (isMediaWidgetVisible) {
      mediaWidgetContainer.style.display = 'block';
      setMediaWidgetPosition(mediaWidgetPos.x, mediaWidgetPos.y);
      if (window.anime && !skipSave) {
        anime({
          targets: mediaWidgetSurface,
          opacity: [0, 1],
          scale: [0.92, 1],
          duration: 240,
          easing: 'easeOutCubic',
          complete: reportMediaWidgetHitRect
        });
      } else {
        reportMediaWidgetHitRect();
      }
      if (!skipSave) {
        postToHost({ type: 'saveWidgetSettings', widgetId: 'media', settings: { visible: true } });
        showToast('Медиа-виджет открыт');
      }
      // Переводим капсулу Dynamic Island в режим текста песни
      requestLyricsForCurrentTrack();
    } else {
      mediaWidgetContainer.style.display = 'none';
      reportMediaWidgetHitRect();
      if (!skipSave) {
        postToHost({ type: 'saveWidgetSettings', widgetId: 'media', settings: { visible: false } });
      }
      // Возвращаем капсулу Dynamic Island в обычный режим
      syncLyricsModeLayout();
    }
  }

  function setupMediaWidget() {
    if (!mediaWidgetSurface) return;

    if (mwBtnClose) {
      mwBtnClose.addEventListener('click', (e) => {
        e.stopPropagation();
        setMediaWidgetVisible(false, false);
      });
    }

    if (mwBtnPlay) {
      mwBtnPlay.addEventListener('click', (e) => {
        e.stopPropagation();
        if (window.anime) anime({ targets: mwBtnPlay, scale: [1, 0.85, 1.12, 1], duration: 280, easing: 'spring(1, 80, 10, 0)' });
        userJustToggledPlayback = Date.now();
        mediaData.isPlaying = !mediaData.isPlaying;
        updatePlayPauseIcon(mediaData.isPlaying);
        postToHost({ type: 'mediaPlayPause' });
      });
    }

    if (mwBtnPrev) {
      mwBtnPrev.addEventListener('click', (e) => {
        e.stopPropagation();
        if (window.anime) anime({ targets: mwBtnPrev, scale: [1, 0.85, 1.15, 1], duration: 280, easing: 'spring(1, 80, 10, 0)' });
        postToHost({ type: 'mediaPrev' });
      });
    }

    if (mwBtnNext) {
      mwBtnNext.addEventListener('click', (e) => {
        e.stopPropagation();
        if (window.anime) anime({ targets: mwBtnNext, scale: [1, 0.85, 1.15, 1], duration: 280, easing: 'spring(1, 80, 10, 0)' });
        postToHost({ type: 'mediaNext' });
      });
    }

    if (mwProgressTrack) {
      const updateMwSeek = (evt) => {
        if (!mediaData.duration || mediaData.duration <= 0) return;
        const rect = mwProgressTrack.getBoundingClientRect();
        const pct = Math.max(0, Math.min(1, (evt.clientX - rect.left) / rect.width));
        const targetPos = Math.round(pct * mediaData.duration);
        if (mwProgressFill) mwProgressFill.style.width = (pct * 100) + '%';
        if (mwTimeCurr) mwTimeCurr.textContent = formatTime(targetPos);
        if (mediaProgressFill) mediaProgressFill.style.width = (pct * 100) + '%';
        if (mediaTimeCurr) mediaTimeCurr.textContent = formatTime(targetPos);
        mediaData.position = targetPos;
        pendingSeekPos = targetPos;
      };

      mwProgressTrack.addEventListener('pointerdown', (e) => {
        e.stopPropagation();
        isSeekingTrack = true;
        updateMwSeek(e);
        const onMove = (me) => { if (isSeekingTrack) updateMwSeek(me); };
        const onUp = () => {
          isSeekingTrack = false;
          commitSeek();
          window.removeEventListener('pointermove', onMove);
          window.removeEventListener('pointerup', onUp);
        };
        window.addEventListener('pointermove', onMove);
        window.addEventListener('pointerup', onUp);
      });
    }

    // Перетаскивание отдельного медиа-виджета с желейной физикой
    let draggingMw = false;
    let mwStartX = 0, mwStartY = 0;
    let mwInitLeft = 0, mwInitTop = 0;
    let mwMoved = false;

    mediaWidgetSurface.addEventListener('pointerdown', (e) => {
      if (e.button !== 0) return;
      if (e.target.closest('button, .media-progress-track')) return;
      draggingMw = true;
      mwMoved = false;
      mwStartX = e.clientX;
      mwStartY = e.clientY;
      mwInitLeft = mediaWidgetPos.x;
      mwInitTop = mediaWidgetPos.y;

      try { mediaWidgetSurface.setPointerCapture(e.pointerId); } catch (_) {}

      const onMove = (me) => {
        if (!draggingMw) return;
        const dx = me.clientX - mwStartX;
        const dy = me.clientY - mwStartY;
        if (Math.hypot(dx, dy) > 4) {
          if (!mwMoved) {
            mwMoved = true;
            mediaWidgetSurface.classList.add('is-dragging');
            postToHost({ type: 'dragStart' });
            if (mediaWidgetJelly) {
              mediaWidgetJelly.startDrag(me.clientX, me.clientY);
            }
          }
          if (mediaWidgetJelly) {
            mediaWidgetJelly.updateDrag(me.clientX, me.clientY);
          }
          setMediaWidgetPosition(mwInitLeft + dx, mwInitTop + dy);
        }
      };

      const onUp = (ue) => {
        if (!draggingMw) return;
        draggingMw = false;
        window.removeEventListener('pointermove', onMove);
        window.removeEventListener('pointerup', onUp);
        window.removeEventListener('pointercancel', onUp);
        try { if (ue && ue.pointerId) mediaWidgetSurface.releasePointerCapture(ue.pointerId); } catch (_) {}

        if (mwMoved) {
          mediaWidgetSurface.classList.remove('is-dragging');
          postToHost({ type: 'dragEnd' });
          if (mediaWidgetJelly) {
            mediaWidgetJelly.endDrag();
          }
          postToHost({
            type: 'saveWidgetPosition',
            widgetId: 'media',
            x: mediaWidgetPos.x,
            y: mediaWidgetPos.y
          });
        } else if (mediaWidgetJelly) {
          mediaWidgetJelly.impulse(1.2, -1.0, 0);
        }
      };

      window.addEventListener('pointermove', onMove, { passive: false });
      window.addEventListener('pointerup', onUp);
      window.addEventListener('pointercancel', onUp);
    });
  }

  // ==========================================================================
  // Клики и инициализация
  // ==========================================================================

  if (btnDetachIsland) {
    btnDetachIsland.addEventListener('click', (e) => {
      e.stopPropagation();
      setMediaWidgetVisible(!isMediaWidgetVisible, false);
    });
  }

  btnCollapseIsland.addEventListener('click', (e) => {
    e.stopPropagation();
    collapseIsland();
  });

  window.addEventListener('DOMContentLoaded', () => {
    if (window.WDCJelly) {
      islandMorpher = new window.WDCJelly.JellyMorpher(islandSurface, { w: 220, h: 38, r: 20 });
      islandJelly = new window.WDCJelly.JellyBody(islandSurface, { stiffness: 210, damping: 11.5, maxStretch: 0.20, maxLag: 14, onSettle: reportHitRegionToHost });
      if (mediaWidgetSurface) {
        mediaWidgetJelly = new window.WDCJelly.JellyBody(mediaWidgetSurface, { stiffness: 205, damping: 11.0, maxStretch: 0.20, maxLag: 14, onSettle: reportMediaWidgetHitRect });
      }
    }
    setupHostListeners();
    setupIslandDragging();
    setupMediaWidget();
    reportHitRegionToHost();
    reportMediaWidgetHitRect();
    postToHost({ type: 'ready' });

    window.addEventListener('resize', () => {
      reportHitRegionToHost();
      reportMediaWidgetHitRect();
    });
  });

  // Экспорт API в глобальную область (для Центра управления Right Shift)
  window.setIslandPosition = setIslandPosition;
  window.WDC_Island = {
    getState: () => ({
      visible: !isHidden,
      mediaWidgetVisible: isMediaWidgetVisible,
      themeColor: (styleColorHex && styleColorHex.textContent) || '#007AFF'
    }),
    setVisible: (vis) => {
      setIslandHidden(!vis);
    },
    setMediaWidgetVisible: (vis) => {
      setMediaWidgetVisible(!!vis, false);
    },
    resetPosition: () => {
      setIslandPosition(-1, 10);
      postToHost({ type: 'saveWidgetPosition', widgetId: 'island', x: -1, y: 10 });
    },
    setThemeColor: (color) => {
      applyIslandTheme(color);
      postToHost({ type: 'setIslandThemeColor', color: color });
    }
  };

})();
