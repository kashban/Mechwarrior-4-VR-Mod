// A click on a picture of the gallery shows it at its full size in the page; without this script the link
// simply opens the picture.
(function () {
  'use strict';
  var viewer = document.getElementById('viewer');
  if (!viewer || typeof viewer.showModal !== 'function') {
    return;
  }
  var picture = viewer.querySelector('img');
  var caption = viewer.querySelector('p');
  document.querySelectorAll('.gallery:not(.videos) figure > a').forEach(function (link) {
    link.addEventListener('click', function (event) {
      event.preventDefault();
      picture.src = link.getAttribute('href');
      picture.alt = link.querySelector('img').alt;
      caption.textContent = link.parentElement.querySelector('figcaption').textContent;
      viewer.showModal();
    });
  });
  viewer.addEventListener('click', function () {
    viewer.close();
  });
})();
