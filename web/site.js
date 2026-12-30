// API++'s pages' script (built into apipp; docs/web.md). The pages work
// without it; with it, the search form shows the chosen kind's filters
// only, the tab list follows the mode, search results are sorted and
// paged here, in the browser (the server sends them all at once), and the
// Config box's palette is set as soon as it is picked.
(function () {
	'use strict';

	function each(list, f) {
		Array.prototype.forEach.call(list, f);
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

	// The results: sorted by a click on a column's header, paged.
	function setUpResults() {
		var table = document.getElementById('results');
		if (!table || !table.tBodies.length) {
			return;
		}
		var body = table.tBodies[0];
		var rows = Array.prototype.slice.call(body.rows);
		var heads = table.tHead.rows[1].cells;
		var size = parseInt(table.tHead.rows[1].getAttribute('data-page'), 10) || 20;
		var page = 0, column = 0, descending = false;
		if (!rows.length) {
			return;
		}
		each(rows, function (r, i) {
			r.order = i; // the server's: by id
		});

		function pages() {
			return Math.max(1, Math.ceil(rows.length / size));
		}

		// The pager: first, prev, page n of m, next, last; go to; per page.
		var cell = table.createTFoot().insertRow().insertCell();
		cell.colSpan = heads.length;
		cell.className = 'bar pager';
		function control(label, go) {
			var a = document.createElement('a');
			a.href = '#';
			a.textContent = label;
			a.addEventListener('click', function (e) {
				e.preventDefault();
				go();
				draw();
			});
			cell.appendChild(a);
			return a;
		}
		function number(value, min, title) {
			var input = document.createElement('input');
			input.type = 'number';
			input.min = min;
			input.value = value;
			input.title = title;
			return input;
		}
		var first = control('first', function () { page = 0; });
		var prev = control('prev', function () { page--; });
		var info = document.createElement('span');
		cell.appendChild(info);
		var next = control('next', function () { page++; });
		var last = control('last', function () { page = pages() - 1; });
		var jump = number(1, 1, 'the page to go to');
		var go = document.createElement('button');
		go.type = 'button';
		go.textContent = 'go';
		var perPage = number(size, 10, 'results per page, 10 to 100');
		perPage.max = 100;
		var jumpLabel = document.createElement('span');
		jumpLabel.textContent = 'page ';
		var sizeLabel = document.createElement('span');
		sizeLabel.textContent = ' per page ';
		each([jumpLabel, jump, go, sizeLabel, perPage], function (e) {
			cell.appendChild(e);
		});
		function jumpTo() {
			var n = parseInt(jump.value, 10);
			if (!isNaN(n)) {
				page = n - 1;
			}
			draw();
		}
		go.addEventListener('click', jumpTo);
		jump.addEventListener('keydown', function (e) {
			if (e.key === 'Enter') {
				jumpTo();
			}
		});
		perPage.addEventListener('change', function () {
			var n = parseInt(perPage.value, 10);
			var top = page * size; // the first row shown stays on the page
			size = isNaN(n) ? 20 : Math.min(100, Math.max(10, n));
			perPage.value = size;
			page = Math.floor(top / size);
			draw();
		});

		function draw() {
			page = Math.min(Math.max(page, 0), pages() - 1);
			var from = page * size, to = Math.min(rows.length, from + size);
			each(rows, function (r, i) {
				r.hidden = i < from || i >= to;
			});
			info.textContent = ' ' + (from + 1) + '-' + to + ' of ' + rows.length + ' (page ' + (page + 1) + ' of ' + pages() + ') ';
			jump.max = pages();
			jump.value = page + 1;
			each([first, prev], function (a) {
				a.className = page === 0 ? 'off' : '';
			});
			each([next, last], function (a) {
				a.className = page === pages() - 1 ? 'off' : '';
			});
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
			page = 0;
			draw();
		}
		function mark() {
			each(heads, function (th, i) {
				th.className = i === column ? (descending ? 'desc' : 'asc') : '';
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

	setUpForm();
	setUpResults();
	setUpConfig();
})();
