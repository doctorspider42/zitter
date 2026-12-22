R"VIEWER(<!doctype html>
<html lang="{{language}}" data-strings="{{strings}}">
<meta charset="utf-8">
<meta name="color-scheme" content="light dark">
<link rel="stylesheet" href="viewer.css">
<header>
  <div class="group">
    <button id="panel" data-label="pages" data-icon="panel" aria-expanded="false" aria-controls="side"></button>
    <label class="pages" hidden><input id="page" data-label="page" inputmode="numeric" autocomplete="off"><span id="count"></span></label>
  </div>
  <div class="group">
    <button id="zoomOut" data-label="zoomOut" data-icon="minus"></button>
    <button id="scale" class="text" data-label="actualSize">100%</button>
    <button id="zoomIn" data-label="zoomIn" data-icon="plus"></button>
    <button id="fit" data-label="fit" data-icon="fit" aria-pressed="false"></button>
  </div>
  <div class="group end">
    <button id="rotate" data-label="rotate" data-icon="rotate"></button>
    <button id="find" data-label="find" data-icon="search"></button>
    <button id="print" data-label="print" data-icon="print"></button>
    <button id="save" data-label="save" data-icon="download"></button>
  </div>
  <div id="progress"></div>
</header>
<main>
  <aside id="side" hidden>
    <div class="tabs" role="tablist" hidden>
      <button role="tab" id="pagesTab" aria-selected="true" aria-controls="thumbs"></button>
      <button role="tab" id="outlineTab" aria-selected="false" aria-controls="outline"></button>
    </div>
    <div id="thumbs" role="tabpanel"></div>
    <div id="outline" role="tabpanel" hidden></div>
  </aside>
  <section id="content"></section>
  <form id="password" hidden>
    <div class="lock" data-icon="lock"></div>
    <input type="password" data-label="password" autocomplete="off">
    <p role="alert"></p>
    <button class="primary"></button>
  </form>
  <p id="failed" role="alert" hidden></p>
</main>
<script src="viewer.js"></script>
</html>
)VIEWER"
