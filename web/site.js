// API++'s pages' script (built into apipp; docs/web.md). The pages work
// without it; with it, the search form shows the chosen kind's filters
// only, the tab list follows the mode, search results are sorted and
// paged here, in the browser (the server sends them all at once), a
// leaderboard is paged here too (its runs asked for in blocks as the pages
// need them), so is the scores function's list (its blocks asked for by
// replay id, its total counted apart), and the Config box's palette is
// set as soon as it is picked.
(function () {
	'use strict';

	function each(list, f) {
		Array.prototype.forEach.call(list, f);
	}

	function number(n) {
		return n.toLocaleString('en-US');
	}

	// The search form.
	function setUpForm() {
		var kind = document.getElementById('search-in');
		if (!kind) {
			return;
		}
		// The rows of the other kinds hidden, their fields disabled (not sent).
		function show() {
			each(document.querySelectorAll('tr[data-for]'), function (row) {
				var on = row.getAttribute('data-for') === kind.value;
				row.hidden = !on;
				each(row.querySelectorAll('input, select'), function (field) {
					field.disabled = !on;
				});
			});
		}
		kind.addEventListener('change', show);
		window.addEventListener('pageshow', show); // (a page restored by Back)
		show();

		// The levels' tabs: those of the chosen mode.
		var tab = document.getElementById('search-tab');
		var mode = document.getElementById('search-level-mode');
		if (tab && mode) {
			var tabs = JSON.parse(tab.getAttribute('data-tabs'));
			mode.addEventListener('change', function () {
				var keep = tab.value;
				tab.textContent = '';
				tab.add(new Option('any', ''));
				each(tabs[mode.value || 'any'], function (t) {
					tab.add(new Option(t[1], t[0], false, t[0] === keep));
				});
			});
		}

		// Empty fields are not sent (shorter addresses).
		var form = document.getElementById('search');
		form.addEventListener('submit', function () {
			each(document.querySelectorAll('[form="search"]'), function (field) {
				if ((field.tagName === 'INPUT' || field.tagName === 'SELECT') && field.value === '') {
					field.disabled = true;
				}
			});
		});
	}

	// A pager in `cell`: first, prev, "a-b of n (page p of m)", next, last;
	// a page to go to; rows per page (10 to 100). The controls change
	// state.page and state.size, then call changed(); the caller keeps
	// state.pages and calls the returned show(from, to, count, note) to
	// write the pager's text (`note` instead of it: "loading..."). With
	// state.open the total is not known: state.countText stands for it,
	// there is no last page, and next goes while state.more.
	function makePager(cell, state, changed) {
		function control(label, go) {
			var a = document.createElement('a');
			a.href = '#';
			a.textContent = label;
			a.addEventListener('click', function (e) {
				e.preventDefault();
				go();
				changed();
			});
			cell.appendChild(a);
			return a;
		}
		function input(value, min, title) {
			var field = document.createElement('input');
			field.type = 'number';
			field.min = min;
			field.value = value;
			field.title = title;
			return field;
		}
		function text(t) {
			var span = document.createElement('span');
			span.textContent = t;
			return span;
		}
		var first = control('first', function () { state.page = 0; });
		var prev = control('prev', function () { state.page--; });
		var info = text('');
		cell.appendChild(info);
		var next = control('next', function () { state.page++; });
		var last = control('last', function () { state.page = state.pages - 1; });
		var jump = input(1, 1, 'the page to go to');
		var go = document.createElement('button');
		go.type = 'button';
		go.textContent = 'go';
		var perPage = input(state.size, 10, 'rows per page, 10 to 100');
		perPage.max = 100;
		each([text('page '), jump, go, text(' per page '), perPage], function (e) {
			cell.appendChild(e);
		});
		function jumpTo() {
			var n = parseInt(jump.value, 10);
			if (!isNaN(n)) {
				state.page = n - 1;
			}
			changed();
		}
		go.addEventListener('click', jumpTo);
		jump.addEventListener('keydown', function (e) {
			if (e.key === 'Enter') {
				jumpTo();
			}
		});
		perPage.addEventListener('change', function () {
			var n = parseInt(perPage.value, 10);
			var top = state.page * state.size; // the first row shown stays on the page
			state.size = isNaN(n) ? 20 : Math.min(100, Math.max(10, n));
			perPage.value = state.size;
			state.page = Math.floor(top / state.size);
			changed();
		});
		return function show(from, to, count, note) {
			var of = state.open ? state.countText || 'more' : number(count);
			info.textContent = ' ' + (note || ((state.open ? to > from : count) ? number(from + 1) + '-' + number(to) + ' of ' + of
				: 'none') + ' (page ' + number(state.page + 1) + (state.open ? '' : ' of ' + number(state.pages)) + ')') + ' ';
			jump.max = state.open ? '' : state.pages;
			jump.value = state.page + 1;
			each([first, prev], function (a) {
				a.className = state.page === 0 ? 'off' : '';
			});
			next.className = (state.open ? !state.more : state.page === state.pages - 1) ? 'off' : '';
			last.className = state.open || state.page === state.pages - 1 ? 'off' : '';
		};
	}

	// A table paged here (the search results, a replay's analysis): sorted
	// by a click on a column's header, paged.
	function setUpResults(table) {
		if (!table.tBodies.length) {
			return;
		}
		var body = table.tBodies[0];
		var rows = Array.prototype.slice.call(body.rows);
		var heads = table.tHead.rows[1].cells;
		var state = {page: 0, size: parseInt(table.tHead.rows[1].getAttribute('data-page'), 10) || 20, pages: 1};
		var column = 0, descending = false;
		if (!rows.length) {
			return;
		}
		each(rows, function (r, i) {
			r.order = i; // the server's: by id
		});
		var cell = table.createTFoot().insertRow().insertCell();
		cell.colSpan = heads.length;
		cell.className = 'bar pager';
		var show = makePager(cell, state, draw);

		function draw() {
			state.pages = Math.max(1, Math.ceil(rows.length / state.size));
			state.page = Math.min(Math.max(state.page, 0), state.pages - 1);
			var from = state.page * state.size, to = Math.min(rows.length, from + state.size);
			each(rows, function (r, i) {
				r.hidden = i < from || i >= to;
			});
			show(from, to, rows.length);
		}

		function key(row, c) {
			var td = row.cells[c];
			var v = td.getAttribute('data-v');
			return v !== null ? v : td.textContent;
		}
		function sortBy(c) {
			descending = c === column ? !descending : false;
			column = c;
			var numeric = heads[c].getAttribute('data-sort') === 'num';
			var sign = descending ? -1 : 1;
			rows.sort(function (a, b) {
				var ka = key(a, c), kb = key(b, c);
				var d = numeric ? parseFloat(ka) - parseFloat(kb)
					: ka.localeCompare(kb, undefined, {sensitivity: 'base', numeric: true});
				return sign * d || a.order - b.order; // equal ones by id
			});
			each(rows, function (r) {
				body.appendChild(r);
			});
			mark();
			state.page = 0;
			draw();
		}
		function mark() {
			each(heads, function (th, i) {
				// (classList: a header's own classes, its alignment, stay.)
				th.classList.toggle('asc', i === column && !descending);
				th.classList.toggle('desc', i === column && descending);
			});
		}
		each(heads, function (th, i) {
			th.tabIndex = 0;
			th.title = 'sort by ' + th.textContent;
			th.addEventListener('click', function () {
				sortBy(i);
			});
			th.addEventListener('keydown', function (e) {
				if (e.key === 'Enter' || e.key === ' ') {
					e.preventDefault();
					sortBy(i);
				}
			});
		});
		mark();
		draw();
	}

	// A leaderboard, a ranking, the spreads or the players: by place, paged here. The page comes with
	// one block of rows (ranks from a multiple of the block size); the
	// others are asked for when a page needs them (/level/N/scores?from=R&
	// count=B, or the ranking's /rankings/block?...&from=R&count=B: rows as
	// the page has them), and the blocks either side of the page ahead of
	// time, so that next and prev do not wait. At most kKept blocks are
	// kept: those farthest from the page go first.
	function setUpBoard(table) {
		if (!table || !table.tBodies.length || !table.tFoot) {
			return;
		}
		var kKept = 50;
		var head = table.tHead.rows[1];
		var attr = function (name) {
			return parseInt(head.getAttribute(name), 10) || 0;
		};
		var src = head.getAttribute('data-src');
		var block = attr('data-block') || 100, total = attr('data-total');
		var state = {page: 0, size: attr('data-page') || 20, pages: 1};
		state.page = Math.floor(attr('data-start') / state.size);
		var body = table.tBodies[0];
		var rows = {};      // by rank
		var blocks = {};    // by block: 'loading', 'loaded' or 'failed'
		function keep(tr) {
			rows[parseInt(tr.getAttribute('data-rank'), 10)] = tr;
		}
		each(Array.prototype.slice.call(body.rows), keep);
		blocks[Math.floor(attr('data-from') / block)] = 'loaded';
		var cell = table.tFoot.rows[0].cells[0];
		cell.textContent = ''; // (the links for pages without the script)
		var show = makePager(cell, state, draw);

		function load(b) {
			if (b < 0 || b * block >= total || blocks[b]) {
				return;
			}
			blocks[b] = 'loading';
			fetch(src + (src.indexOf('?') < 0 ? '?' : '&') + 'from=' + b * block + '&count=' + block).then(function (response) {
				if (!response.ok) {
					throw new Error('HTTP ' + response.status);
				}
				return response.text();
			}).then(function (html) {
				var got = new DOMParser().parseFromString(html, 'text/html').querySelector('table');
				total = parseInt(got.getAttribute('data-total'), 10) || 0;
				each(Array.prototype.slice.call(got.tBodies[0].rows), function (tr) {
					keep(document.importNode(tr, true));
				});
				blocks[b] = 'loaded';
				forget();
				draw();
			}).catch(function () {
				blocks[b] = 'failed';
				draw();
			});
		}
		function forget() {
			var here = Math.floor(state.page * state.size / block);
			var loaded = Object.keys(blocks).filter(function (k) {
				return blocks[k] === 'loaded';
			}).map(Number).sort(function (a, b) {
				return Math.abs(b - here) - Math.abs(a - here);
			});
			loaded.slice(0, Math.max(0, loaded.length - kKept)).forEach(function (k) {
				delete blocks[k];
				for (var r = k * block; r < (k + 1) * block; r++) {
					delete rows[r];
				}
			});
		}
		function draw() {
			state.pages = Math.max(1, Math.ceil(total / state.size));
			state.page = Math.min(Math.max(state.page, 0), state.pages - 1);
			var from = state.page * state.size, to = Math.min(total, from + state.size);
			var waiting = false, failed = false;
			for (var b = Math.floor(from / block); from < to && b <= Math.floor((to - 1) / block); b++) {
				if (blocks[b] === 'failed') {
					failed = true;
					delete blocks[b]; // (asked for again at the next try)
				} else if (blocks[b] !== 'loaded') {
					waiting = true;
					load(b);
				}
			}
			if (!waiting && !failed) {
				body.textContent = '';
				for (var r = from; r < to; r++) {
					if (rows[r]) {
						body.appendChild(rows[r]);
					}
				}
				load(Math.floor(from / block) - 1);
				load(Math.floor(Math.max(from, to - 1) / block) + 1);
				// (The address keeps its query, the place in it.)
				var query = location.search.replace(/^\?/, '').split('&').filter(function (p) {
					return p && p.indexOf('from=') !== 0;
				});
				if (from) {
					query.push('from=' + from);
				}
				history.replaceState(null, '', location.pathname + (query.length ? '?' + query.join('&') : ''));
			}
			show(from, to, total, waiting ? 'loading...' : failed ? 'the runs could not be read: try again' : '');
		}
		draw();
	}

	// The scores function's form: the tab list follows the type and the
	// mode; only what differs from the defaults is sent.
	function setUpScoresForm() {
		var type = document.getElementById('scores-type');
		var mode = document.getElementById('scores-mode');
		var tab = document.getElementById('scores-tab');
		if (!type || !mode || !tab) {
			return;
		}
		var tabs = JSON.parse(tab.getAttribute('data-tabs'));
		function fill() {
			var keep = tab.value;
			tab.textContent = '';
			tab.add(new Option('any', ''));
			each(tabs[type.value][mode.value || 'any'], function (t) {
				tab.add(new Option(t[1], t[0], false, t[0] === keep));
			});
		}
		type.addEventListener('change', fill);
		mode.addEventListener('change', fill);
		var fields = document.querySelectorAll('[form="scores"]');
		window.addEventListener('pageshow', function () { // (a page restored by Back)
			each(fields, function (f) {
				f.disabled = false;
			});
		});
		document.getElementById('scores').addEventListener('submit', function () {
			each(fields, function (f) {
				if ((f.tagName === 'SELECT' || (f.tagName === 'INPUT' && f.type !== 'checkbox' && f.type !== 'hidden')) &&
						f.value === '') {
					f.disabled = true;
				}
			});
			if (type.value === 'level') {
				type.disabled = true;
			}
			each([['obsolete', true], ['blacklisted', false]], function (c) {
				var box = document.getElementById('scores-' + c[0]), hidden = box.previousElementSibling;
				box.disabled = box.checked === c[1] || !box.checked;
				hidden.disabled = box.checked === c[1] || box.checked;
			});
		});
	}

	// The scores function's list: newest first, its blocks of runs asked
	// for by replay id (the block after a loaded one: ?before=its last id;
	// before one: ?after=its first; near the top, by position), the blocks
	// around the page ahead of time, at most 50 kept. The total is counted
	// apart (up to a cap) or learnt at the list's end.
	function setUpScores() {
		var table = document.getElementById('scores-list');
		if (!table || !table.tBodies.length || !table.tFoot) {
			return;
		}
		var kKept = 50;
		var head = table.tHead.rows[1];
		var attr = function (name) {
			return parseInt(head.getAttribute(name), 10) || 0;
		};
		var src = head.getAttribute('data-src'), query = head.getAttribute('data-query') || '';
		var block = attr('data-block') || 100, maxOffset = attr('data-offset'), cap = attr('data-cap');
		var total = null; // exact, once known
		var state = {page: 0, size: attr('data-page') || 20, pages: 1, open: true, countText: '', more: true};
		var body = table.tBodies[0];
		var rows = {};      // by position (0 the newest)
		var blocks = {};    // by block: 'loading', 'loaded' or 'failed'
		function address(base, more) {
			var all = [query, more].filter(function (s) {
				return s;
			}).join('&');
			return base + (all ? '?' + all : '');
		}
		function take(from, trs, more) {
			trs.forEach(function (tr, i) {
				rows[from + i] = tr;
			});
			blocks[from / block] = 'loaded';
			if (!more) {
				total = from + trs.length;
			}
		}
		take(attr('data-from'), Array.prototype.slice.call(body.rows), head.getAttribute('data-more') === '1');
		state.page = Math.floor(attr('data-start') / state.size);
		var cell = table.tFoot.rows[0].cells[0];
		cell.textContent = ''; // (the links for pages without the script)
		var show = makePager(cell, state, draw);
		function id(position) {
			return rows[position].getAttribute('data-id');
		}
		// The cursor that reaches block b ('' by position), null if none does.
		function cursor(b) {
			if (b > 0 && blocks[b - 1] === 'loaded' && rows[b * block - 1]) {
				return '&before=' + id(b * block - 1);
			}
			if (blocks[b + 1] === 'loaded' && rows[(b + 1) * block]) {
				return '&after=' + id((b + 1) * block);
			}
			return b * block <= maxOffset ? '' : null;
		}
		function load(b) {
			if (b < 0 || blocks[b] || (total !== null && b * block >= total)) {
				return;
			}
			var at = cursor(b);
			if (at === null) {
				return;
			}
			blocks[b] = 'loading';
			fetch(address(src, 'from=' + b * block + '&count=' + block + at)).then(function (response) {
				if (!response.ok) {
					throw new Error('HTTP ' + response.status);
				}
				return response.text();
			}).then(function (html) {
				var got = new DOMParser().parseFromString(html, 'text/html').querySelector('table');
				var from = parseInt(got.getAttribute('data-from'), 10) || 0;
				var trs = Array.prototype.slice.call(got.tBodies[0].rows).map(function (tr) {
					return document.importNode(tr, true);
				});
				if (from !== b * block) {
					// The list moved under us (newer runs came in): start
					// again from what came.
					rows = {};
					blocks = {};
					total = null;
					state.page = Math.floor(from / state.size);
				}
				take(from, trs, got.getAttribute('data-more') === '1');
				forget();
				draw();
			}).catch(function () {
				blocks[b] = 'failed';
				draw();
			});
		}
		function forget() {
			var here = Math.floor(state.page * state.size / block);
			var loaded = Object.keys(blocks).filter(function (k) {
				return blocks[k] === 'loaded';
			}).map(Number).sort(function (a, b) {
				return Math.abs(b - here) - Math.abs(a - here);
			});
			loaded.slice(0, Math.max(0, loaded.length - kKept)).forEach(function (k) {
				delete blocks[k];
				for (var r = k * block; r < (k + 1) * block; r++) {
					delete rows[r];
				}
			});
		}
		// A page whose first block no cursor reaches (far down, its
		// neighbours not loaded) moves to the nearest that one does.
		function reachable(page) {
			var b = Math.floor(page * state.size / block);
			if (blocks[b] === 'loaded' || cursor(b) !== null) {
				return page;
			}
			var best = Math.floor(maxOffset / block);
			Object.keys(blocks).forEach(function (k) {
				k = Number(k);
				if (blocks[k] === 'loaded') {
					each([k - 1, k, k + 1], function (c) {
						if (c >= 0 && Math.abs(c - b) < Math.abs(best - b)) {
							best = c;
						}
					});
				}
			});
			return Math.floor(best * block / state.size);
		}
		function draw() {
			state.open = total === null;
			state.pages = state.open ? Infinity : Math.max(1, Math.ceil(total / state.size));
			state.page = reachable(Math.min(Math.max(state.page, 0), state.pages - 1));
			var from = state.page * state.size, to = from + state.size;
			if (total !== null) {
				to = Math.min(to, total);
			}
			var waiting = false, failed = false;
			for (var b = Math.floor(from / block); b <= Math.floor((to - 1) / block); b++) {
				if (total !== null && b * block >= total) {
					break;
				}
				if (blocks[b] === 'failed') {
					failed = true;
					delete blocks[b]; // (asked for again at the next try)
				} else if (blocks[b] !== 'loaded') {
					waiting = true;
					load(b);
				}
			}
			if (!waiting && !failed) {
				body.textContent = '';
				var shown = from;
				for (var r = from; r < to; r++) {
					if (rows[r]) {
						body.appendChild(rows[r]);
						shown = r + 1;
					}
				}
				to = shown;
				state.more = total === null || to < total;
				load(Math.floor(from / block) - 1);
				load(Math.floor(Math.max(from, to - 1) / block) + 1);
				var start = Math.floor(from / block) * block;
				history.replaceState(null, '', address(location.pathname, from && rows[start]
					? 'from=' + from + (start ? '&before=' + (Number(id(start)) + 1) : '') : ''));
			}
			show(from, to, total || 0, waiting ? 'loading...' : failed ? 'the runs could not be read: try again' : '');
		}
		draw();
		// The total, counted apart: exact up to the cap, else "10,000+".
		fetch(address(head.getAttribute('data-count'), '')).then(function (response) {
			return response.ok ? response.text() : '-1';
		}).then(function (t) {
			var n = parseInt(t, 10);
			if (total === null) {
				if (n >= 0 && n <= cap) {
					total = n;
				} else {
					state.countText = n > cap ? number(cap) + '+' : 'many';
				}
				draw();
			}
		}).catch(function () {
			state.countText = 'many';
			draw();
		});
	}

	// The Config box: no button needed.
	function setUpConfig() {
		var palette = document.getElementById('config-palette');
		var button = document.getElementById('config-set');
		if (!palette || !button) {
			return;
		}
		button.hidden = true;
		palette.addEventListener('change', function () {
			palette.form.submit();
		});
	}

	// The rankings' form: the rows of the kind chosen (data-kinds), the
	// others' fields left out of what is sent.
	function setUpRankingsForm() {
		var kinds = document.querySelectorAll('input[form="rankings"][name="ranking"]');
		if (!kinds.length) {
			return;
		}
		function show() {
			var kind = '';
			each(kinds, function (k) {
				if (k.checked) {
					kind = k.value;
				}
			});
			each(document.querySelectorAll('tr[data-kinds]'), function (row) {
				var on = row.getAttribute('data-kinds').split(' ').indexOf(kind) >= 0;
				row.hidden = !on;
				each(row.querySelectorAll('input'), function (field) {
					field.disabled = !on;
				});
			});
		}
		each(kinds, function (k) {
			k.addEventListener('change', show);
		});
		window.addEventListener('pageshow', show); // (a page restored by Back)
		show();
	}

	// The campaign lists' and spreads' forms: the tab list follows the type
	// (when there is a choice of it) and the mode. Every field is sent,
	// empty for any (no parameters at all: the page's defaults).
	function setUpCampaignForm() {
		var mode = document.getElementById('campaign-mode');
		var tab = document.getElementById('campaign-tab');
		if (!mode || !tab) {
			return;
		}
		var type = document.getElementById('campaign-type');
		var tabs = JSON.parse(tab.getAttribute('data-tabs'));
		// (With a type: its modes first, the mode kept if it has it.)
		function fillModes() {
			var keep = mode.value;
			var byMode = tabs[type.value] || {};
			mode.textContent = '';
			mode.add(new Option('any', ''));
			each(['solo', 'coop', 'race'], function (m) {
				if (byMode[m]) {
					mode.add(new Option(m, m, false, m === keep));
				}
			});
			fill();
		}
		function fill() {
			var keep = tab.value;
			var byMode = type ? tabs[type.value] || {} : tabs;
			tab.textContent = '';
			tab.add(new Option('any', ''));
			each(byMode[mode.value || 'any'] || [], function (t) {
				tab.add(new Option(t[1], t[0], false, t[0] === keep));
			});
		}
		mode.addEventListener('change', fill);
		if (type) {
			type.addEventListener('change', fillModes);
		}
	}

	setUpForm();
	setUpCampaignForm();
	each(document.querySelectorAll('table.paged'), setUpResults);
	setUpBoard(document.getElementById('board'));
	setUpBoard(document.getElementById('ranking'));
	setUpBoard(document.getElementById('spreads-list'));
	setUpBoard(document.getElementById('players-list'));
	setUpRankingsForm();
	setUpScoresForm();
	setUpScores();
	setUpConfig();
})();
