/**
 * WDC — Liquid Jelly Spring Physics Engine
 * Real 2nd-order damped harmonic oscillator with:
 * - Refresh-rate independent velocity (px/sec) + EMA smoothing
 * - Volume-preserving 2D squash & stretch (scaleX * scaleY ≈ 1)
 * - 2D shear (skewX, skewY) + inertial pendulum tilt (rotate)
 * - Elastic position lag (translate3d) with overshoot on sudden stop/reverse
 * - Acceleration jiggle impulse on whip/shake
 * Zero CPU when settled.
 */
(function (global) {
  'use strict';

  class JellyBody {
    constructor(el, opts = {}) {
      this.el = el;
      // Пружина деформации (мягче и живее для настоящего эффекта желе)
      this.stiffness = opts.stiffness ?? 210;
      this.damping = opts.damping ?? 11.5;
      // Пружина инерционного отставания позиции
      this.lagStiffness = opts.lagStiffness ?? 190;
      this.lagDamping = opts.lagDamping ?? 13;

      this.maxStretch = opts.maxStretch ?? 0.20;
      this.maxSkewX = opts.maxSkewX ?? 9.5;
      this.maxSkewY = opts.maxSkewY ?? 4.5;
      this.maxRotate = opts.maxRotate ?? 5.5;
      this.maxLag = opts.maxLag ?? 14;
      this.velocityScale = opts.velocityScale ?? 950; // px/s для насыщения tanh
      this.onSettle = opts.onSettle || null;

      // Состояние пружин
      this.sx = 0; this.vsx = 0;
      this.sy = 0; this.vsy = 0;
      this.skx = 0; this.vskx = 0;
      this.sky = 0; this.vsky = 0;
      this.rot = 0; this.vrot = 0;
      this.lagX = 0; this.vlagX = 0;
      this.lagY = 0; this.vlagY = 0;

      // Цели пружин
      this.targetSx = 0;
      this.targetSy = 0;
      this.targetSkx = 0;
      this.targetSky = 0;
      this.targetRot = 0;
      this.targetLagX = 0;
      this.targetLagY = 0;

      // Трекинг перетаскивания (px/sec)
      this.isDragging = false;
      this.lastDragX = 0;
      this.lastDragY = 0;
      this.lastDragTime = 0;
      this.smoothVx = 0;
      this.smoothVy = 0;

      this.rafId = null;
      this.lastTime = 0;
      this.active = false;
    }

    // Мгновенный желейный импульс (клик, захват, переключение вкладки)
    impulse(dvx = 1.8, dvy = -1.5, dvsk = 0, dvrot = 0) {
      this.vsx += dvx;
      this.vsy += dvy;
      this.vskx += dvsk;
      this.vrot += dvrot;
      this.wake();
    }

    // Начало перетаскивания: тактильное сжатие под курсором
    startDrag(clientX, clientY) {
      this.isDragging = true;
      this.lastDragX = clientX;
      this.lastDragY = clientY;
      this.lastDragTime = performance.now();
      this.smoothVx = 0;
      this.smoothVy = 0;
      // Мягкий «хват» желе
      this.impulse(1.15, -1.0, 0, 0);
    }

    // Обновление позиции курсора во время перетаскивания (независимо от Гц монитора/мыши)
    updateDrag(clientX, clientY) {
      const now = performance.now();
      if (!this.isDragging) {
        this.startDrag(clientX, clientY);
        return;
      }

      const dtMs = Math.max(4, Math.min(80, now - this.lastDragTime));
      const dtSec = dtMs / 1000;
      const dx = clientX - this.lastDragX;
      const dy = clientY - this.lastDragY;

      this.lastDragX = clientX;
      this.lastDragY = clientY;
      this.lastDragTime = now;

      const rawVx = dx / dtSec;
      const rawVy = dy / dtSec;

      const prevVx = this.smoothVx;
      const prevVy = this.smoothVy;

      // Сглаженная скорость (EMA) — убирает шум сенсора, но мгновенно чувствует рывки
      const alpha = 0.48;
      this.smoothVx = prevVx * (1 - alpha) + rawVx * alpha;
      this.smoothVy = prevVy * (1 - alpha) + rawVy * alpha;

      // Рывок ускорения (смена направления / резкий старт) -> прямой импульс в пружину
      const accelX = (this.smoothVx - prevVx) / this.velocityScale;
      const accelY = (this.smoothVy - prevVy) / this.velocityScale;
      if (Math.abs(accelX) > 0.12 || Math.abs(accelY) > 0.12) {
        const axClamped = Math.max(-2.2, Math.min(2.2, accelX));
        const ayClamped = Math.max(-2.2, Math.min(2.2, accelY));
        this.vskx -= axClamped * 18;
        this.vsky -= ayClamped * 8;
        this.vrot += axClamped * 10;
        this.vsx += (Math.abs(axClamped) - Math.abs(ayClamped) * 0.7) * 0.65;
        this.vsy += (Math.abs(ayClamped) - Math.abs(axClamped) * 0.7) * 0.65;
      }

      this._applyVelocityTargets(this.smoothVx, this.smoothVy);
      this.wake();
    }

    // Совместимость со старым вызовом (если передают дельту за кадр)
    applyDragVelocity(vxPerFrame, vyPerFrame) {
      this._applyVelocityTargets(vxPerFrame * 60, vyPerFrame * 60);
      this.wake();
    }

    _applyVelocityTargets(vx, vy) {
      // Нормализуем через tanh: отзывчиво на обычной скорости, плавно ограничивается на сверхбыстрой
      const nx = Math.tanh(vx / this.velocityScale);
      const ny = Math.tanh(vy / this.velocityScale);
      const ax = Math.abs(nx);
      const ay = Math.abs(ny);

      // Объёмосохраняющее растяжение по оси движения и сжатие поперёк
      const stretchX = ax * this.maxStretch - ay * (this.maxStretch * 0.72);
      const stretchY = ay * this.maxStretch - ax * (this.maxStretch * 0.72);

      this.targetSx = Math.max(-this.maxStretch * 0.85, Math.min(this.maxStretch, stretchX));
      this.targetSy = Math.max(-this.maxStretch * 0.85, Math.min(this.maxStretch, stretchY));

      // 2D-сдвиг (shear) и инерционный наклон
      this.targetSkx = -nx * this.maxSkewX;
      this.targetSky = -ny * this.maxSkewY;
      this.targetRot = nx * this.maxRotate;

      // Эластичное отставание тела от курсора (создаёт живую массу и перелёт при остановке)
      this.targetLagX = -nx * this.maxLag;
      this.targetLagY = -ny * this.maxLag;
    }

    // Завершение перетаскивания: упругий отскок и затухающее желейное колебание
    endDrag() {
      const vx = this.smoothVx;
      const vy = this.smoothVy;
      this.isDragging = false;
      this.smoothVx = 0;
      this.smoothVy = 0;

      this.targetSx = 0;
      this.targetSy = 0;
      this.targetSkx = 0;
      this.targetSky = 0;
      this.targetRot = 0;
      this.targetLagX = 0;
      this.targetLagY = 0;

      const nx = Math.tanh(vx / this.velocityScale);
      const ny = Math.tanh(vy / this.velocityScale);
      const speedMag = Math.min(1.6, Math.hypot(nx, ny));

      // Инерционный «перелёт» вперёд по движению при отпускании
      this.vlagX += nx * 130;
      this.vlagY += ny * 130;
      this.vskx += nx * 42;
      this.vrot -= nx * 24;

      if (Math.abs(nx) >= Math.abs(ny)) {
        this.vsx -= (1.1 + speedMag * 1.9);
        this.vsy += (1.0 + speedMag * 1.6);
      } else {
        this.vsy -= (1.1 + speedMag * 1.9);
        this.vsx += (1.0 + speedMag * 1.6);
      }
      this.wake();
    }

    // Совместимость со старым вызовом
    release(lastVx = 0, lastVy = 0) {
      if (this.isDragging) {
        this.endDrag();
        return;
      }
      this.smoothVx = lastVx * 60;
      this.smoothVy = lastVy * 60;
      this.endDrag();
    }

    wake() {
      if (global.WDC_JELLY_ENABLED === false) return;
      if (this.active) return;
      this.active = true;
      this.lastTime = performance.now();
      this.el.style.transition = 'none';
      this.rafId = requestAnimationFrame(this._step);
    }

    _step = (now) => {
      const dt = Math.min(0.032, Math.max(0.004, (now - this.lastTime) / 1000));
      this.lastTime = now;

      // Если пользователь держит виджет, но остановил курсор — плавно гасим скорость и цели к 0,
      // чтобы тело красиво отпружинило и успокоилось прямо в руке
      if (this.isDragging && (now - this.lastDragTime) > 22) {
        const decay = Math.pow(0.08, dt * 4.5);
        this.smoothVx *= decay;
        this.smoothVy *= decay;
        this._applyVelocityTargets(this.smoothVx, this.smoothVy);
      } else if (!this.isDragging) {
        this.targetSx = 0;
        this.targetSy = 0;
        this.targetSkx = 0;
        this.targetSky = 0;
        this.targetRot = 0;
        this.targetLagX = 0;
        this.targetLagY = 0;
      }

      // Интегрирование затухающего гармонического осциллятора (semi-implicit Euler)
      const k = this.stiffness;
      const c = this.damping;
      const kl = this.lagStiffness;
      const cl = this.lagDamping;

      this.vsx  += (k  * (this.targetSx   - this.sx)   - c  * this.vsx)   * dt; this.sx   += this.vsx   * dt;
      this.vsy  += (k  * (this.targetSy   - this.sy)   - c  * this.vsy)   * dt; this.sy   += this.vsy   * dt;
      this.vskx += (k  * (this.targetSkx  - this.skx)  - c  * this.vskx)  * dt; this.skx  += this.vskx  * dt;
      this.vsky += (k  * (this.targetSky  - this.sky)  - c  * this.vsky)  * dt; this.sky  += this.vsky  * dt;
      this.vrot += (k  * (this.targetRot  - this.rot)  - c  * this.vrot)  * dt; this.rot  += this.vrot  * dt;
      this.vlagX += (kl * (this.targetLagX - this.lagX) - cl * this.vlagX) * dt; this.lagX += this.vlagX * dt;
      this.vlagY += (kl * (this.targetLagY - this.lagY) - cl * this.vlagY) * dt; this.lagY += this.vlagY * dt;

      const scaleX = 1 + Math.max(-0.26, Math.min(0.28, this.sx));
      const scaleY = 1 + Math.max(-0.26, Math.min(0.28, this.sy));
      const skewX = Math.max(-13, Math.min(13, this.skx));
      const skewY = Math.max(-7, Math.min(7, this.sky));
      const rot = Math.max(-9, Math.min(9, this.rot));
      const lx = Math.max(-22, Math.min(22, this.lagX));
      const ly = Math.max(-22, Math.min(22, this.lagY));

      this.el.style.transform =
        `translate3d(${lx.toFixed(2)}px, ${ly.toFixed(2)}px, 0) ` +
        `rotate(${rot.toFixed(2)}deg) ` +
        `skew(${skewX.toFixed(2)}deg, ${skewY.toFixed(2)}deg) ` +
        `scale(${scaleX.toFixed(4)}, ${scaleY.toFixed(4)})`;

      const isSettled =
        !this.isDragging &&
        Math.abs(this.sx) < 0.0006 && Math.abs(this.vsx) < 0.002 &&
        Math.abs(this.sy) < 0.0006 && Math.abs(this.vsy) < 0.002 &&
        Math.abs(this.skx) < 0.015 && Math.abs(this.vskx) < 0.03 &&
        Math.abs(this.sky) < 0.015 && Math.abs(this.vsky) < 0.03 &&
        Math.abs(this.rot) < 0.015 && Math.abs(this.vrot) < 0.03 &&
        Math.abs(this.lagX) < 0.05 && Math.abs(this.vlagX) < 0.2 &&
        Math.abs(this.lagY) < 0.05 && Math.abs(this.vlagY) < 0.2;

      if (isSettled) {
        this.sx = this.sy = this.skx = this.sky = this.rot = this.lagX = this.lagY = 0;
        this.vsx = this.vsy = this.vskx = this.vsky = this.vrot = this.vlagX = this.vlagY = 0;
        this.active = false;
        this.rafId = null;
        this.el.style.transform = '';
        this.el.style.transition = '';
        if (this.onSettle) this.onSettle();
      } else {
        this.rafId = requestAnimationFrame(this._step);
      }
    };
  }

  /**
   * Пружинный морфинг размеров (width / height / borderRadius) с объёмной желейностью
   * специально для Dynamic Island (Свернут <-> Развернут)
   */
  class JellyMorpher {
    constructor(el, initial = { w: 220, h: 38, r: 20 }) {
      this.el = el;
      this.w = this.tw = initial.w;
      this.h = this.th = initial.h;
      this.r = this.tr = initial.r;
      this.vw = 0; this.vh = 0; this.vr = 0;
      this.stiffness = 230;
      this.damping = 14.5;
      this.active = false;
      this.rafId = null;
      this.lastTime = 0;
      this.onComplete = null;
    }

    morphTo(w, h, r, onComplete) {
      this.tw = w;
      this.th = h;
      this.tr = r;
      this.onComplete = onComplete || null;
      if (!this.active) {
        this.active = true;
        this.lastTime = performance.now();
        this.rafId = requestAnimationFrame(this._step);
      }
    }

    snapTo(w, h, r) {
      if (this.rafId) cancelAnimationFrame(this.rafId);
      this.active = false;
      this.w = this.tw = w;
      this.h = this.th = h;
      this.r = this.tr = r;
      this.vw = this.vh = this.vr = 0;
      this.el.style.width = `${w}px`;
      this.el.style.height = `${h}px`;
      this.el.style.borderRadius = `${r}px`;
      this.el.style.transform = '';
    }

    _step = (now) => {
      const dt = Math.min(0.032, Math.max(0.004, (now - this.lastTime) / 1000));
      this.lastTime = now;

      const aw = this.stiffness * (this.tw - this.w) - this.damping * this.vw;
      const ah = this.stiffness * (this.th - this.h) - this.damping * this.vh;
      const ar = this.stiffness * (this.tr - this.r) - this.damping * this.vr;

      this.vw += aw * dt; this.w += this.vw * dt;
      this.vh += ah * dt; this.h += this.vh * dt;
      this.vr += ar * dt; this.r += this.vr * dt;

      // Желейное растяжение/сжатие пропорционально скорости морфинга
      const sx = 1 + Math.max(-0.08, Math.min(0.10, (Math.abs(this.vw) * 0.00018) - (Math.abs(this.vh) * 0.00011)));
      const sy = 1 + Math.max(-0.08, Math.min(0.10, (Math.abs(this.vh) * 0.00022) - (Math.abs(this.vw) * 0.00010)));

      this.el.style.width = `${Math.max(120, this.w).toFixed(1)}px`;
      this.el.style.height = `${Math.max(32, this.h).toFixed(1)}px`;
      this.el.style.borderRadius = `${Math.max(14, this.r).toFixed(1)}px`;
      this.el.style.transform = `scale(${sx.toFixed(4)}, ${sy.toFixed(4)})`;

      const settled =
        Math.abs(this.tw - this.w) < 0.3 && Math.abs(this.vw) < 1.2 &&
        Math.abs(this.th - this.h) < 0.3 && Math.abs(this.vh) < 1.2;

      if (settled) {
        this.w = this.tw; this.h = this.th; this.r = this.tr;
        this.vw = this.vh = this.vr = 0;
        this.active = false;
        this.rafId = null;
        this.el.style.width = `${this.tw}px`;
        this.el.style.height = `${this.th}px`;
        this.el.style.borderRadius = `${this.tr}px`;
        this.el.style.transform = '';
        if (this.onComplete) {
          const cb = this.onComplete;
          this.onComplete = null;
          cb();
        }
      } else {
        this.rafId = requestAnimationFrame(this._step);
      }
    };
  }

  global.WDCJelly = { JellyBody, JellyMorpher };
})(window);
