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
        {"Transducer", "Geber", "Sonde", "Transductor"}};
    for (auto row : translations)
        if (english == row.en)
            return lang == L::de ? row.de : lang == L::fr ? row.fr : lang == L::es ? row.es : row.en;
    return std::string(english);
}
} // namespace helm::boat
