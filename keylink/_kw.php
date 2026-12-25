<?php
/* Gemeinsame Hilfen für die KiraAMO-Bereiche (Datei mit _ = wird nicht als eigene Karte gezeigt).
   Firmware, Installer und Skripte kommen von GitHub Pages (Build aus github.com/Kirakodo/KiraAMO) über
   /_scripts/php/keylink/espamo/firmware.php. _update.php meldet geänderte PHP-Dateien im Log. */
@include_once __DIR__ . '/_update.php';
if (!function_exists('kw_basis')) {
	function kw_basis()
	{
		return '/_scripts/php/keylink/espamo/firmware.php?datei=';
	}
	function kw_kopf()
	{
		static $fertig = false;
		if ($fertig) return '';
		$fertig = true;
		$v = (int)(time() / 600);   // höchstens 10 Minuten alter Cache
		return '<link rel="stylesheet" href="' . kw_basis() . 'kiraamo.css&amp;v=' . $v . '">'
			. '<script defer src="' . kw_basis() . 'kiraamo.js&amp;v=' . $v . '"></script>';
	}
}
