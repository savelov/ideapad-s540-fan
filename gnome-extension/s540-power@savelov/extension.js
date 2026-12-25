// Read-only top bar indicator: "8 W · 3100 RPM", details in its menu.
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import St from 'gi://St';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PanelMenu from 'resource:///org/gnome/shell/ui/panelMenu.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';

Gio._promisify(Gio.File.prototype, 'load_contents_async');
Gio._promisify(Gio.File.prototype, 'enumerate_children_async');
Gio._promisify(Gio.FileEnumerator.prototype, 'next_files_async');

const INTERVAL = 2;      // seconds
const AVERAGE = 3;       // power is spiky: average this many readings
const AC = '/sys/class/power_supply/ACAD/online';
const BAT = '/sys/class/power_supply/BAT1';
const HWMON = '/sys/devices/platform/s540_fan/hwmon';
const ROWS = ['System total', 'From charger', 'Battery', 'Fan 1', 'Fan 2', 'Inside 1', 'Inside 2', 'Inside 3'];

export default class S540PowerExtension extends Extension {
    enable() {
        this._cancel = new Gio.Cancellable();
        this._history = [];
        this._online = null;
        this._busy = false;

        this._button = new PanelMenu.Button(0.5, this.metadata.name);
        this._label = new St.Label({
            text: '…',
            y_align: Clutter.ActorAlign.CENTER,
            style: 'font-feature-settings: "tnum";',
        });
        this._button.add_child(this._label);

        this._rows = new Map();
        for (const name of ROWS) {
            const item = new PopupMenu.PopupMenuItem(name, {reactive: false});
            item.label.x_expand = true;
            const value = new St.Label({text: '–', style: 'margin-left: 24px;'});
            item.add_child(value);
            this._button.menu.addMenuItem(item);
            this._rows.set(name, value);
        }
        Main.panel.addToStatusArea(this.uuid, this._button);

        this._tick();
        this._timer = GLib.timeout_add_seconds(GLib.PRIORITY_LOW, INTERVAL, () => {
            this._tick();
            return GLib.SOURCE_CONTINUE;
        });
    }

    disable() {
        GLib.source_remove(this._timer);
        this._timer = null;
        this._cancel.cancel();
        this._cancel = null;
        this._button.destroy();
        this._button = null;
        this._label = null;
        this._rows = null;
        this._history = null;
    }

    _tick() {
        if (this._busy)
            return;
        this._busy = true;
        const cancel = this._cancel;
        this._update(cancel)
            .catch(e => {
                if (!cancel.is_cancelled())
                    console.error(`${this.uuid}: ${e.message}`);
            })
            .finally(() => {
                if (cancel === this._cancel)
                    this._busy = false;
            });
    }

    async _text(path, cancel) {
        try {
            const [bytes] = await Gio.File.new_for_path(path).load_contents_async(cancel);
            return new TextDecoder().decode(bytes).trim();
        } catch {
            return null;    // driver not loaded, or no value right now
        }
    }

    async _number(path, cancel) {
        const text = await this._text(path, cancel);
        return text === null || text === '' ? null : Number(text);
    }

    // The hwmonN number changes when the driver is reloaded.
    async _hwmon(cancel) {
        try {
            const children = await Gio.File.new_for_path(HWMON).enumerate_children_async(
                'standard::name', Gio.FileQueryInfoFlags.NONE, GLib.PRIORITY_LOW, cancel);
            const [info] = await children.next_files_async(1, GLib.PRIORITY_LOW, cancel);
            return info ? `${HWMON}/${info.get_name()}` : null;
        } catch {
            return null;
        }
    }

    async _update(cancel) {
        const h = await this._hwmon(cancel) ?? '/nonexistent';
        const [online, status, percent, system, charger, charging, fan1, fan2, t1, t2, t3] = await Promise.all([
            this._number(AC, cancel),
            this._text(`${BAT}/status`, cancel),
            this._number(`${BAT}/capacity`, cancel),
            this._number(`${h}/power1_input`, cancel),
            this._number(`${h}/power2_input`, cancel),
            this._number(`${h}/power3_input`, cancel),
            this._number(`${h}/fan1_input`, cancel),
            this._number(`${h}/fan2_input`, cancel),
            this._number(`${h}/temp1_input`, cancel),
            this._number(`${h}/temp2_input`, cancel),
            this._number(`${h}/temp3_input`, cancel),
        ]);
        if (cancel.is_cancelled())
            return;

        // Start a new average when the charger is plugged or unplugged.
        if (online !== this._online)
            this._history = [];
        this._online = online;
        // null for a moment after that: keep showing the last average, if any.
        if (system !== null)
            this._history = [...this._history, system].slice(-AVERAGE);
        else if (fan1 === null)
            this._history = [];    // driver gone
        const watts = this._history.length
            ? Math.round(this._history.reduce((a, b) => a + b) / this._history.length / 1e6)
            : null;

        const fans = [fan1, fan2].filter(v => v !== null);
        const rpm = fans.length ? Math.max(...fans) : null;
        const show = (v, unit) => v === null ? '–' : `${v} ${unit}`;
        const celsius = v => show(v === null ? null : v / 1000, '°C');

        this._label.text = `${show(watts, 'W')} · ${show(rpm, 'RPM')}`;
        const set = (name, text) => (this._rows.get(name).text = text);
        set('System total', show(watts, 'W'));
        set('From charger', online === 0 ? 'unplugged' : show(charger === null ? null : Math.round(charger / 1e6), 'W'));
        set('Battery', `${status ?? '–'}, ${show(percent, '%')}${charging > 0 ? `, +${(charging / 1e6).toFixed(1)} W` : ''}`);
        set('Fan 1', show(fan1, 'RPM'));
        set('Fan 2', show(fan2, 'RPM'));
        set('Inside 1', celsius(t1));
        set('Inside 2', celsius(t2));
        set('Inside 3', celsius(t3));
    }
}
