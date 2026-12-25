<?php
/* Gemeinsame Hilfen für die KiraAMO-Bereiche (Datei mit _ = wird nicht als eigene Karte gezeigt).
   Firmware, Installer und Skripte kommen von GitHub Pages (Build aus github.com/Kirakodo/KiraAMO),
   auf devsven.de liegen nur diese PHP-Dateien. Sie aktualisieren sich selbst aus GitHub (_update.php). */
@include_once __DIR__ . '/_update.php';
if (!function_exists('kw_basis')) {
	function kw_basis()
	{
		return 'https://kirakodo.github.io/KiraAMO/';
	}
	function kw_kopf()
	{
		static $fertig = false;
		if ($fertig) return '';
		$fertig = true;
		$v = (int)(time() / 600);   // höchstens 10 Minuten alter Cache
		return '<link rel="stylesheet" href="' . kw_basis() . 'kiraamo.css?v=' . $v . '">'
			. '<script defer src="' . kw_basis() . 'kiraamo.js?v=' . $v . '"></script>';
	}
}
