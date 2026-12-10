(() => {
  'use strict';

  const POLL_MS = 2500;
  const REQ_TIMEOUT_MS = 4000;
  const STALE_MS = 10000;
  const TANK_TOP_Y = 24;
  const TANK_BOT_Y = 236;

  const $ = (id) => document.getElementById(id);

  const el = {
    deviceName: $('deviceName'),
    connPill: $('connPill'),
    connText: $('connText'),
    updatedText: $('updatedText'),
    staleBanner: $('staleBanner'),
    staleTitle: $('staleTitle'),
    staleMsg: $('staleMsg'),
    sourceTag: $('sourceTag'),
    stateBadge: $('stateBadge'),
    tankStage: $('tankStage'),
    liquidLevel: $('liquidLevel'),
    primaryValue: $('primaryValue'),
    secondaryValue: $('secondaryValue'),
    estimateChip: $('estimateChip'),
    capacityBar: $('capacityBar'),
    capacityValue: $('capacityValue'),
    healthCard: $('healthCard'),
    healthIcon: $('healthIcon'),
    healthLabel: $('healthLabel'),
    warningList: $('warningList'),
    pumpState: $('pumpState'),
    pumpMode: $('pumpMode'),
    sensorStatus: $('sensorStatus'),
    sensorType: $('sensorType'),
    etaCard: $('etaCard'),
    etaLabel: $('etaLabel'),
    etaValue: $('etaValue'),
    todayCard: $('todayCard'),
    todayValue: $('todayValue'),
  };

  let timerId = null;
  let inFlight = false;
  let lastSuccessMs = 0;
  let failCount = 0;
  let lastData = null;

  const IC_OK = '<svg viewBox="0 0 24 24" width="19" height="19" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"><path d="M20 6 9 17l-5-5"/></svg>';
  const IC_WARN = '<svg viewBox="0 0 24 24" width="19" height="19" fill="none" stroke="currentColor" stroke-width="2.1" stroke-linecap="round" stroke-linejoin="round"><path d="M10.3 3.9 1.8 18a2 2 0 0 0 1.7 3h17a2 2 0 0 0 1.7-3L13.7 3.9a2 2 0 0 0-3.4 0Z"/><path d="M12 9v4"/><path d="M12 17h.01"/></svg>';
  const IC_STOP = '<svg viewBox="0 0 24 24" width="19" height="19" fill="none" stroke="currentColor" stroke-width="2.1" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="9"/><path d="m15 9-6 6"/><path d="m9 9 6 6"/></svg>';

  function fmtDuration(sec) {
    const s = Math.max(0, Math.round(sec));
    if (s < 60) return s + 's';
    const m = Math.floor(s / 60);
    if (m < 60) return m + ' min';
    const h = Math.floor(m / 60);
    const rm = m % 60;
    return rm > 0 ? h + 'h ' + rm + 'm' : h + 'h';
  }

  function fmtLiters(v) {
    return Math.round(v).toLocaleString() + ' L';
  }

  function setPill(node, cls, text) {
    node.className = 'pill ' + cls;
    const span = node.querySelector('span');
    if (span) span.textContent = text;
    else node.textContent = text;
  }

  function setLiquidPct(pct) {
    const clamped = Math.max(0, Math.min(100, pct));
    const y = TANK_BOT_Y - (clamped / 100) * (TANK_BOT_Y - TANK_TOP_Y);
    el.liquidLevel.style.transform = 'translateY(' + y.toFixed(1) + 'px)';
  }

  function setTankStateClass(state) {
    el.tankStage.classList.remove('state-empty', 'state-low', 'state-normal', 'state-full', 'state-unavailable');
    el.tankStage.classList.add('state-' + state);
  }

  function sensorLabel(type) {
    if (type === 'PRESSURE_HX710') return 'Pressure sensor';
    if (type === 'RESISTIVE_REED') return 'Multi-step reed';
    if (type === 'FLOAT_SWITCH') return 'Float switch';
    return 'No sensor';
  }

  function sensorHealthLabel(s) {
    if (s === 'GOOD') return 'Good';
    if (s === 'CALIBRATION_NEEDED') return 'Calibration needed';
    if (s === 'CHECK_SENSOR') return 'Check sensor';
    return 'Unavailable';
  }

  function pumpStateLabel(s) {
    if (s === 'RUNNING') return 'Running';
    if (s === 'COOLDOWN') return 'Cooldown';
    if (s === 'STOPPED_PROTECTION') return 'Stopped for protection';
    return 'Off';
  }

  function pumpModeLabel(m) {
    if (m === 'AUTOMATIC') return 'Mode: Automatic';
    if (m === 'MANUAL') return 'Mode: Manual';
    return 'Mode: Off';
  }

  function renderWater(w, isConnStale) {
    const type = w.sensorType || 'FLOAT_SWITCH';
    const src = isConnStale ? 'STALE' : (w.source || 'UNAVAILABLE');
    const valid = Boolean(w.measurementValid) && !isConnStale && src !== 'STALE' && src !== 'UNAVAILABLE';
    const cap = typeof w.capacityLiters === 'number' && w.capacityLiters > 0 ? w.capacityLiters : null;
    const estPct = typeof w.estimatedLevelPct === 'number' ? w.estimatedLevelPct : null;

    if (cap !== null) {
      el.capacityBar.classList.remove('hidden');
      el.capacityValue.textContent = fmtLiters(cap);
    } else {
      el.capacityBar.classList.add('hidden');
    }

    el.estimateChip.classList.add('hidden');
    el.primaryValue.classList.remove('is-text');

    if (type === 'FLOAT_SWITCH') {
      const fs = valid ? (w.floatState || 'UNAVAILABLE') : 'UNAVAILABLE';
      el.sourceTag.textContent = src === 'STALE' ? 'Reading stale · Float switch' : 'Float switch';

      if (fs === 'FULL') {
        setTankStateClass('full');
        setLiquidPct(92);
        el.primaryValue.classList.add('is-text');
        el.primaryValue.textContent = 'Full';
        el.secondaryValue.textContent = 'High threshold reached';
        setPill(el.stateBadge, 'pill-ok', 'Full');
      } else if (fs === 'BELOW_FULL') {
        setTankStateClass('normal');
        setLiquidPct(52);
        el.primaryValue.classList.add('is-text');
        el.primaryValue.textContent = 'Below full';
        el.secondaryValue.textContent = 'Below full threshold';
        setPill(el.stateBadge, 'pill-info', 'Normal');
      } else if (fs === 'LOW') {
        setTankStateClass('low');
        setLiquidPct(18);
        el.primaryValue.classList.add('is-text');
        el.primaryValue.textContent = 'Low water';
        el.secondaryValue.textContent = 'Refill threshold active';
        setPill(el.stateBadge, 'pill-warn', 'Low');
      } else {
        setTankStateClass('unavailable');
        setLiquidPct(50);
        el.primaryValue.classList.add('is-text');
        el.primaryValue.textContent = src === 'STALE' ? 'Stale' : 'Unavailable';
        el.secondaryValue.textContent = src === 'STALE' ? 'Waiting for live update' : 'Level unavailable';
        setPill(el.stateBadge, 'pill-neutral', src === 'STALE' ? 'Stale' : 'Unavailable');
      }

      if (estPct !== null && !isConnStale) {
        el.estimateChip.textContent = 'Estimated ~' + Math.round(estPct) + '%';
        el.estimateChip.classList.remove('hidden');
      }
      return;
    }

    // Pressure or Multi-step Reed sensor
    const pct = typeof w.levelPct === 'number' ? w.levelPct : null;
    const vol = typeof w.volumeLiters === 'number' ? w.volumeLiters : null;

    if (valid && pct !== null) {
      const rPct = Math.max(0, Math.min(100, Math.round(pct)));
      setLiquidPct(rPct);
      el.primaryValue.textContent = rPct + '%';

      if (vol !== null && cap !== null) {
        el.secondaryValue.textContent = fmtLiters(vol) + ' of ' + fmtLiters(cap);
      } else if (vol !== null) {
        el.secondaryValue.textContent = fmtLiters(vol) + ' available';
      } else {
        el.secondaryValue.textContent = sensorLabel(type);
      }

      if (rPct <= 2) {
        setTankStateClass('empty');
        setPill(el.stateBadge, 'pill-err', 'Empty');
      } else if (rPct < 25) {
        setTankStateClass('low');
        setPill(el.stateBadge, 'pill-warn', 'Low');
      } else if (rPct >= 88) {
        setTankStateClass('full');
        setPill(el.stateBadge, 'pill-ok', 'Full');
      } else {
        setTankStateClass('normal');
        setPill(el.stateBadge, 'pill-info', 'Normal');
      }

      if (src === 'DISCRETE') {
        el.sourceTag.textContent = 'Measured discrete step · ' + sensorLabel(type);
        if (estPct !== null && Math.abs(estPct - pct) >= 2) {
          el.estimateChip.textContent = 'Estimated ~' + Math.round(estPct) + '%';
          el.estimateChip.classList.remove('hidden');
        }
      } else if (src === 'ESTIMATED') {
        el.sourceTag.textContent = 'Estimated water level';
        el.estimateChip.textContent = 'Estimated';
        el.estimateChip.classList.remove('hidden');
      } else {
        el.sourceTag.textContent = 'Live measured · ' + sensorLabel(type);
      }
    } else if (!isConnStale && estPct !== null) {
      const rEst = Math.max(0, Math.min(100, Math.round(estPct)));
      setLiquidPct(rEst);
      setTankStateClass(rEst < 25 ? 'low' : (rEst >= 88 ? 'full' : 'normal'));
      el.primaryValue.textContent = '~' + rEst + '%';
      el.secondaryValue.textContent = 'Estimated water level';
      el.estimateChip.textContent = 'Estimated';
      el.estimateChip.classList.remove('hidden');
      el.sourceTag.textContent = 'Estimated · Direct reading unavailable';
      setPill(el.stateBadge, 'pill-info', 'Estimated');
    } else {
      setTankStateClass('unavailable');
      setLiquidPct(50);
      el.primaryValue.classList.add('is-text');
      el.primaryValue.textContent = src === 'STALE' ? 'Stale' : 'Unavailable';
      el.secondaryValue.textContent = w.sensorStatus === 'CALIBRATION_NEEDED'
        ? 'Sensor needs calibration'
        : (src === 'STALE' ? 'Waiting for fresh reading' : 'Level unavailable');
      el.sourceTag.textContent = sensorLabel(type) + ' · ' + (src === 'STALE' ? 'Stale' : 'Unavailable');
      setPill(el.stateBadge, 'pill-neutral', src === 'STALE' ? 'Stale' : 'Unavailable');
    }
  }

  function renderHealth(h) {
    const cat = (h && h.category) || 'NORMAL';
    el.healthCard.classList.remove('health-normal', 'health-warn', 'health-stop');
    if (cat === 'PUMP_STOPPED_PROTECTION') {
      el.healthCard.classList.add('health-stop');
      el.healthIcon.innerHTML = IC_STOP;
      el.healthLabel.textContent = 'Pump stopped for protection';
    } else if (cat === 'ATTENTION_REQUIRED') {
      el.healthCard.classList.add('health-warn');
      el.healthIcon.innerHTML = IC_WARN;
      el.healthLabel.textContent = 'Attention required';
    } else {
      el.healthCard.classList.add('health-normal');
      el.healthIcon.innerHTML = IC_OK;
      el.healthLabel.textContent = 'System operating normally';
    }

    const warnings = Array.isArray(h && h.warnings) ? h.warnings : [];
    el.warningList.innerHTML = '';
    if (warnings.length === 0) {
      el.warningList.classList.add('hidden');
      return;
    }
    for (let i = 0; i < warnings.length; i++) {
      const item = warnings[i];
      const li = document.createElement('li');
      li.className = 'warning-item' + (item.isProtectionStop ? ' is-stop' : '');
      const t = document.createElement('strong');
      t.textContent = item.title || 'Notice';
      const p = document.createElement('p');
      p.textContent = item.message || '';
      li.appendChild(t);
      li.appendChild(p);
      el.warningList.appendChild(li);
    }
    el.warningList.classList.remove('hidden');
  }

  function renderStatus(d, isConnStale) {
    el.deviceName.textContent = d.deviceName || 'TankView';
    renderWater(d.water || {}, isConnStale);
    renderHealth(d.health || {});

    const pump = d.pump || {};
    el.pumpState.textContent = pumpStateLabel(pump.state);
    el.pumpMode.textContent = pumpModeLabel(pump.mode);

    const w = d.water || {};
    el.sensorStatus.textContent = sensorHealthLabel(w.sensorStatus);
    el.sensorType.textContent = sensorLabel(w.sensorType);

    const est = d.estimate || {};
    if (est.available && typeof est.timeToTargetSec === 'number' && !isConnStale) {
      el.etaCard.classList.remove('hidden');
      el.etaLabel.textContent = est.targetLabel === 'Full' ? 'Time to full' : 'Next refill';
      el.etaValue.textContent = '~' + fmtDuration(est.timeToTargetSec);
    } else {
      el.etaCard.classList.add('hidden');
    }

    if (pump.todayDurationReliable && typeof pump.todayDurationSec === 'number') {
      el.todayCard.classList.remove('hidden');
      el.todayValue.textContent = fmtDuration(pump.todayDurationSec);
    } else {
      el.todayCard.classList.add('hidden');
    }
  }

  function updateFreshness() {
    if (!lastSuccessMs) return;
    const age = Date.now() - lastSuccessMs;
    const sec = Math.max(0, Math.floor(age / 1000));
    el.updatedText.textContent = sec < 2 ? 'Updated just now' : 'Updated ' + sec + 's ago';

    if (failCount >= 2) {
      setPill(el.connPill, 'pill-err', 'Disconnected');
      el.staleBanner.classList.remove('hidden');
      el.staleTitle.textContent = 'Disconnected from TankView';
      el.staleMsg.textContent = 'Trying to reconnect automatically. Readings are not live.';
      if (lastData) renderStatus(lastData, true);
    } else if (age > STALE_MS) {
      setPill(el.connPill, 'pill-warn', 'Stale');
      el.staleBanner.classList.remove('hidden');
      el.staleTitle.textContent = 'Reading is stale';
      el.staleMsg.textContent = 'No fresh response received for ' + sec + ' seconds.';
      if (lastData) renderStatus(lastData, true);
    }
  }

  function scheduleNext(delayMs) {
    if (timerId) clearTimeout(timerId);
    if (document.hidden) return;
    timerId = setTimeout(pollOnce, delayMs);
  }

  async function pollOnce() {
    if (inFlight || document.hidden) return;
    inFlight = true;
    const ctrl = new AbortController();
    const abortTimer = setTimeout(() => ctrl.abort(), REQ_TIMEOUT_MS);

    try {
      const res = await fetch('/api/v1/public/status', {
        method: 'GET',
        headers: { Accept: 'application/json' },
        cache: 'no-store',
        signal: ctrl.signal,
      });
      if (!res.ok) throw new Error('HTTP ' + res.status);
      const body = await res.json();
      if (!body || !body.success || !body.data) throw new Error('Invalid payload');

      failCount = 0;
      lastSuccessMs = Date.now();
      lastData = body.data;
      el.staleBanner.classList.add('hidden');
      setPill(el.connPill, 'pill-ok', 'Live');
      renderStatus(lastData, false);
      updateFreshness();
    } catch (_err) {
      failCount += 1;
      if (lastSuccessMs === 0) {
        setPill(el.connPill, failCount >= 2 ? 'pill-err' : 'pill-warn', failCount >= 2 ? 'Offline' : 'Reconnecting');
        el.staleBanner.classList.remove('hidden');
        el.staleTitle.textContent = 'Unable to reach TankView';
        el.staleMsg.textContent = 'Confirm your device is connected to TankView Wi-Fi. Retrying…';
      } else {
        setPill(el.connPill, failCount >= 2 ? 'pill-err' : 'pill-warn', failCount >= 2 ? 'Disconnected' : 'Reconnecting');
        updateFreshness();
      }
    } finally {
      clearTimeout(abortTimer);
      inFlight = false;
      const nextDelay = failCount === 0 ? POLL_MS : Math.min(8000, POLL_MS + failCount * 1500);
      scheduleNext(nextDelay);
    }
  }

  document.addEventListener('visibilitychange', () => {
    el.tankStage.classList.toggle('paused', document.hidden);
    if (document.hidden) {
      if (timerId) clearTimeout(timerId);
      timerId = null;
    } else {
      pollOnce();
    }
  });

  setInterval(() => {
    if (!document.hidden) updateFreshness();
  }, 1000);

  pollOnce();
})();
