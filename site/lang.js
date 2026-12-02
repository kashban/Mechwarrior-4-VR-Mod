// The page in two languages: English at the site's root, German under de/. A visitor whose browser asks for
// German first is sent from the English page to the German one, once; whoever picks a language with the
// link in the header keeps it (this browser remembers). Without this script both pages simply stay as
// they are, and the link still works.
(function () {
  'use strict';
  var KEY = 'mw4vr-lang';
  var here = document.documentElement.lang === 'de' ? 'de' : 'en';

  function stored() {
    try {
      return window.localStorage.getItem(KEY);
    } catch (e) {
      return null;
    }
  }

  function store(lang) {
    try {
      window.localStorage.setItem(KEY, lang);
    } catch (e) {
      // a private window, storage blocked: the choice holds for this visit's links only
    }
  }

  if (here === 'en') {
    var choice = stored();
    var first = (navigator.languages && navigator.languages[0]) || navigator.language || '';
    if (choice === 'de' || (!choice && /^de\b/i.test(first))) {
      window.location.replace('de/' + window.location.hash);
      return;
    }
  }

  document.addEventListener('DOMContentLoaded', function () {
    document.querySelectorAll('a[data-lang]').forEach(function (link) {
      link.addEventListener('click', function () {
        store(link.getAttribute('data-lang'));
      });
    });
  });
})();
