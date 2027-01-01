#pragma once
#include <uwd/language.hpp>
#include <cstdlib>

namespace helm::boat {
inline uwd::Language language() {
    for (auto key : {"LC_ALL", "LC_MESSAGES", "LANG"})
        if (auto value = std::getenv(key); value && *value)
            return uwd::find_language(value).value_or(uwd::Language::en);
    return uwd::Language::en;
}

// Only static interface labels pass through here. Receiver names, peer
// identities and addresses are supplied by the operator or service.
inline std::string label(std::string_view english, uwd::Language lang) {
    using L = uwd::Language;
    if (lang == L::en) return std::string(english);
    using M = uwd::Message;
    if (english == "Apparent wind") return std::string(uwd::translate(M::apparent_wind, lang));
    if (english == "Roll") return std::string(uwd::translate(M::roll, lang));
    if (english == "Pitch") return std::string(uwd::translate(M::pitch, lang));
    if (english == "Depth") return std::string(uwd::translate(M::depth, lang));
    if (english == "Below keel") return std::string(uwd::translate(M::below_keel, lang));
    if (english == "Below surface") return std::string(uwd::translate(M::below_waterline, lang));
    struct Text {
        const char *en, *de, *fr, *es;
    };
    static constexpr Text translations[]{
        {"Boat data", "Bootsdaten", "Données du bord", "Datos del barco"},
        {"Devices", "Geräte", "Appareils", "Equipos"},
        {"Add device", "Gerät hinzufügen", "Ajouter un appareil", "Añadir equipo"},
        {"+ Add device", "+ Gerät hinzufügen", "+ Ajouter un appareil", "+ Añadir equipo"},
        {"+ Add", "+ Neu", "+ Ajouter", "+ Añadir"},
        {"GPS position", "GPS-Position", "Position GPS", "Posición GPS"},
        {"Speed over ground", "Geschwindigkeit über Grund", "Vitesse sur le fond",
         "Velocidad sobre el fondo"},
        {"Course over ground", "Kurs über Grund", "Route sur le fond", "Rumbo sobre el fondo"},
        {"Depth at transducer", "Tiefe ab Geber", "Profondeur sous sonde", "Profundidad bajo el sensor"},
        {"Depth below keel", "Tiefe unter Kiel", "Profondeur sous quille", "Agua bajo la quilla"},
        {"Depth below surface", "Tiefe ab Oberfläche", "Profondeur sous la surface",
         "Profundidad desde la superficie"},
        {"AIS traffic", "AIS-Verkehr", "Trafic AIS", "Tráfico AIS"},
        {"Wind angle", "Windwinkel", "Angle du vent", "Ángulo de viento"},
        {"True heading", "Rechtweisender Kurs", "Cap vrai", "Rumbo verdadero"},
        {"Magnetic heading", "Magnetkurs", "Cap magnétique", "Rumbo magnético"},
        {"Speed through water", "Fahrt durchs Wasser", "Vitesse surface", "Velocidad en el agua"},
        {"No data", "Keine Daten", "Aucune donnée", "Sin datos"},
        {"No targets", "Keine Ziele", "Aucune cible", "Sin blancos"},
        {"Valid fix", "Position gültig", "Position valide", "Posición válida"},
        {"No fix", "Keine Position", "Pas de position", "Sin posición"},
        {"Expired", "Veraltet", "Expiré", "Caducado"},
        {"Check receiver", "Empfänger prüfen", "Vérifier le récepteur", "Revisar receptor"},
        {"View details", "Details", "Détails", "Detalles"},
        {"Menu", "Menü", "Menu", "Menú"},
        {"Edit", "Bearbeiten", "Modifier", "Editar"},
        {"Cancel", "Abbrechen", "Annuler", "Cancelar"},
        {"Save", "Speichern", "Enregistrer", "Guardar"},
        {"Remove", "Entfernen", "Supprimer", "Eliminar"},
        {"Disable", "Deaktivieren", "Désactiver", "Desactivar"},
        {"Enable", "Aktivieren", "Activer", "Activar"},
        {"Advanced", "Erweitert", "Avancé", "Avanzado"},
        {"Save for later", "Später aktivieren", "Enregistrer pour plus tard", "Guardar para después"},
        {"Save & connect", "Speichern und verbinden", "Enregistrer et connecter", "Guardar y conectar"},
        {"Test input", "Eingang testen", "Tester l’entrée", "Probar entrada"},
        {"Validate", "Prüfen", "Vérifier", "Validar"},
        {"Device name", "Gerätename", "Nom de l’appareil", "Nombre del equipo"},
        {"Boat network", "Bordnetz", "Réseau du bord", "Red del barco"},
        {"USB or serial cable", "USB- oder serielles Kabel", "Câble USB ou série", "Cable USB o serie"},
        {"GPS service", "GPS-Dienst", "Service GPS", "Servicio GPS"},
        {"Signal K server", "Signal-K-Server", "Serveur Signal K", "Servidor Signal K"},
        {"Preferred source", "Bevorzugte Quelle", "Source préférée", "Fuente preferida"},
        {"Depth reference", "Tiefenbezug", "Référence de profondeur", "Referencia de profundidad"},
        {"Details", "Details", "Détails", "Detalles"},
        {"Disabled", "Deaktiviert", "Désactivé", "Desactivado"},
        {"Setup only", "Nur Einrichtung", "Configuration seule", "Solo configuración"},
        {"Offline", "Offline", "Hors ligne", "Sin conexión"},
        {"Multiple GPS sources", "Mehrere GPS-Quellen", "Plusieurs sources GPS", "Varias fuentes GPS"},
        {"No GPS fix", "Keine GPS-Position", "Pas de position GPS", "Sin posición GPS"},
        {"Expired fix", "Veraltete Position", "Position périmée", "Posición caducada"},
        {"Disconnected · retrying", "Getrennt · neuer Versuch", "Déconnecté · nouvel essai",
         "Desconectado · reintentando"},
        {"Connecting", "Verbindungsaufbau", "Connexion en cours", "Conectando"},
        {"Streaming", "Datenstrom aktiv", "Flux actif", "Flujo activo"},
        {"Open · silent", "Offen · keine Daten", "Ouvert · aucun octet", "Abierto · sin datos"},
        {"Bytes · no accepted data", "Bytes · keine gültigen Daten", "Octets · aucune donnée admise",
         "Bytes · sin datos aceptados"},
        {"Receiving", "Empfang aktiv", "Réception active", "Recibiendo"},
        {"In use now", "Aktuell verwendet", "Source active", "En uso ahora"},
        {"Valid alternative", "Gültige Alternative", "Autre source valide", "Alternativa válida"},
        {"No eligible reading", "Kein gültiger Messwert", "Aucune mesure valide", "Sin lectura válida"},
        {"No valid reading", "Kein gültiger Messwert", "Aucune mesure valide", "Sin lectura válida"},
        {"Review preference", "Auswahl prüfen", "Vérifier la préférence", "Revisar preferencia"},
        {"Review correction", "Korrektur prüfen", "Vérifier la correction", "Revisar corrección"},
        {"Review changes", "Änderungen prüfen", "Vérifier les modifications", "Revisar cambios"},
        {"Save & reconnect", "Speichern und neu verbinden", "Enregistrer et reconnecter",
         "Guardar y reconectar"},
        {"Enable for live use", "Für Livebetrieb aktivieren", "Activer en mode réel", "Activar en modo real"},
        {"Device menu", "Gerätemenü", "Menu de l’appareil", "Menú del equipo"},
        {"Remove device?", "Gerät entfernen?", "Retirer cet appareil ?", "¿Eliminar equipo?"},
        {"Confirm removal", "Entfernen bestätigen", "Confirmer le retrait", "Confirmar eliminación"},
        {"Sensor above keel (m)", "Geber über Kiel (m)", "Sonde au-dessus de la quille (m)",
         "Sensor sobre la quilla (m)"},
        {"Sensor below surface (m)", "Geber unter Wasserlinie (m)", "Sonde sous la surface (m)",
         "Sensor bajo la superficie (m)"},
        {"Preview paused", "Vorschau pausiert", "Aperçu suspendu", "Vista previa en pausa"},
        {"Depth expired or receiver changed", "Tiefe veraltet oder Geber gewechselt",
         "Mesure périmée ou source modifiée", "Dato caducado o cambio de sensor"},
        {"Enter a positive distance", "Positiven Abstand eingeben", "Saisir une distance positive",
         "Introduzca una distancia positiva"},
        {"Choose Transducer for zero correction", "Geber für Nullkorrektur wählen",
         "Choisir Sonde pour un décalage nul", "Elija Transductor para no corregir"},
        {"Enter 0.01 to 10.00 m", "0.01 bis 10.00 m eingeben", "Saisir de 0.01 à 10.00 m",
         "Introduzca de 0.01 a 10.00 m"},
        {"Priority", "Priorität", "Priorité", "Prioridad"},
        {"Motion", "Bewegung", "Mouvement", "Movimiento"},
        {"Independent speed and course", "Unabhängige Fahrt und Kurs", "Vitesse et route indépendantes",
         "Velocidad y rumbo independientes"},
        {"Shared recovery", "Gemeinsame Wartezeit", "Délai commun", "Espera común"},
        {"Connect to TCP host", "TCP-Verbindung herstellen", "Connexion à un hôte TCP",
         "Conectar al servidor TCP"},
        {"Listen on UDP", "UDP-Empfang", "Écouter en UDP", "Escuchar por UDP"},
        {"Data format", "Datenformat", "Format des données", "Formato de datos"},
        {"Serial port", "Serieller Anschluss", "Port série", "Puerto serie"},
        {"Available ports", "Verfügbare Anschlüsse", "Ports disponibles", "Puertos disponibles"},
        {"Baud presets", "Baudraten", "Débits prédéfinis", "Velocidades"},
        {"Baud rate", "Baudrate", "Débit en bauds", "Velocidad en baudios"},
        {"Enter manually", "Manuell eingeben", "Saisir manuellement", "Introducir manualmente"},
        {"UDP listen address", "UDP-Empfangsadresse", "Adresse d’écoute UDP", "Dirección de escucha UDP"},
        {"TCP host", "TCP-Host", "Hôte TCP", "Servidor TCP"},
        {"Host", "Host", "Hôte", "Servidor"},
        {"Port", "Port", "Port", "Puerto"},
        {"Discover automatically", "Automatisch suchen", "Détection automatique", "Detección automática"},
        {"GPSD device", "GPSD-Gerät", "Appareil GPSD", "Equipo GPSD"},
        {"Discovery URL", "Erkennungs-URL", "URL de découverte", "URL de detección"},
        {"Validation only", "Nur Prüfung", "Validation seule", "Solo validación"},
        {"5 seconds · bytes only", "5 Sekunden · nur Bytes", "5 secondes · octets seuls",
         "5 segundos · solo bytes"},
        {"Enter a port from 1 to 65535", "Port von 1 bis 65535 eingeben", "Saisir un port de 1 à 65535",
         "Introduzca un puerto de 1 a 65535"},
        {"Enter a serial port", "Seriellen Anschluss eingeben", "Saisir un port série",
         "Introduzca un puerto serie"},
        {"Enter an IPv4 listen address", "IPv4-Empfangsadresse eingeben", "Saisir une adresse IPv4 locale",
         "Introduzca una dirección IPv4 local"},
        {"Enter a host or IP address", "Host oder IP-Adresse eingeben", "Saisir un hôte ou une adresse IP",
         "Introduzca servidor o dirección IP"},
        {"Choose a supported baud rate", "Gültige Baudrate wählen", "Choisir un débit pris en charge",
         "Elija una velocidad válida"},
        {"Use a shorter name", "Kürzeren Namen wählen", "Raccourcir le nom", "Use un nombre más corto"},
        {"No live counters", "Keine Live-Zähler", "Aucun compteur actif", "Sin contadores activos"},
        {"Recent events", "Letzte Ereignisse", "Événements récents", "Eventos recientes"},
        {"Check power and the cable or network.", "Strom und Kabel oder Netzwerk prüfen.",
         "Vérifier alimentation, câble ou réseau.", "Compruebe alimentación, cable o red."},
        {"Review the saved input settings.", "Gespeicherte Eingaben prüfen.",
         "Vérifier la configuration enregistrée.", "Revise los ajustes guardados."},
        {"Live hardware is off in this session.", "Live-Geräte sind ausgeschaltet.",
         "Matériel déconnecté dans cette session.", "Equipos desconectados en esta sesión."},
        {"Choose a GPSD host or pin its device.", "GPSD-Host oder Gerät festlegen.",
         "Choisir un hôte ou appareil GPSD.", "Elija servidor o equipo GPSD."},
        {"Check the antenna and view of the sky.", "Antenne und freie Sicht zum Himmel prüfen.",
         "Vérifier l’antenne et la vue du ciel.", "Compruebe antena y vista del cielo."},
        {"Check data format, filtering and baud.", "Datenformat, Filter und Baudrate prüfen.",
         "Vérifier format, filtre et débit.", "Compruebe formato, filtro y velocidad."},
        {"Only valid readings can be selected.", "Nur gültige Werte sind wählbar.",
         "Seules les mesures valides sont admises.", "Solo se admiten lecturas válidas."},
        {"AIS may be quiet. Check sender and port.", "AIS kann ruhig sein. Sender und Port prüfen.",
         "Silence AIS possible. Vérifier émetteur et port.",
         "El AIS puede estar en silencio. Revise emisor y puerto."},
        {"Transducer", "Geber", "Sonde", "Transductor"}};
    for (auto row : translations)
        if (english == row.en)
            return lang == L::de ? row.de : lang == L::fr ? row.fr : lang == L::es ? row.es : row.en;
    return std::string(english);
}
} // namespace helm::boat
