#pragma once

#define JELLYPS3_STRINGS(X)                                                                    \
  X(Tagline, "Bring Jellyfin to your PlayStation 3", "Jellyfin sur votre PlayStation 3")       \
  X(TabSystem, "System", "Système")                                                            \
  X(TabStorage, "Storage", "Stockage")                                                         \
  X(TabPad, "Controller", "Manette")                                                           \
  X(TabAbout, "Project status", "État du projet")                                              \
  X(Resolution, "Video output", "Sortie vidéo")                                                \
  X(FrameRate, "Frame rate", "Images par seconde")                                             \
  X(MainMemory, "Main memory in use", "Mémoire principale utilisée")                           \
  X(VideoMemory, "Video memory in use", "Mémoire graphique utilisée")                          \
  X(Entropy, "Secure random source", "Source aléatoire sûre")                                  \
  X(Launches, "Launches (stored on disk)", "Lancements (enregistré sur disque)")               \
  X(Language, "Language", "Langue")                                                            \
  X(LanguageName, "English", "Français")                                                       \
  X(Location, "Location", "Emplacement")                                                       \
  X(FreeSpace, "Free space", "Espace libre")                                                   \
  X(Folders, "Application folders", "Dossiers de l'application")                               \
  X(WriteTest, "Write", "Écriture")                                                            \
  X(ReadTest, "Read back", "Relecture")                                                        \
  X(AtomicTest, "Safe file replacement", "Remplacement sûr de fichier")                        \
  X(Checking, "Checking...", "Vérification...")                                                \
  X(Ok, "OK", "OK")                                                                            \
  X(Failed, "Failed", "Échec")                                                                 \
  X(Unavailable, "Not available", "Non disponible")                                            \
  X(PadConnected, "Press any button", "Appuyez sur une touche")                                \
  X(PadMissing, "No controller connected", "Aucune manette connectée")                         \
  X(AboutNow, "Working in this version", "Fonctionnel dans cette version")                     \
  X(AboutNow1, "Interface, controller, storage, settings", "Interface, manette, stockage, réglages") \
  X(AboutNext, "Not available yet", "Pas encore disponible")                                   \
  X(AboutNext1, "Network and HTTPS", "Réseau et HTTPS")                                        \
  X(AboutNext2, "Jellyfin sign-in", "Connexion à Jellyfin")                                    \
  X(AboutNext3, "Media library", "Bibliothèque multimédia")                                    \
  X(AboutNext4, "Video playback", "Lecture vidéo")                                             \
  X(AboutLegal, "Free software, GPL-3.0-or-later. Not affiliated with Jellyfin or Sony.",      \
    "Logiciel libre, GPL-3.0-or-later. Sans lien avec Jellyfin ni Sony.")                      \
  X(HintTabs, "Change tab", "Changer d'onglet")                                                \
  X(HintLanguage, "Language", "Langue")                                                        \
  X(HintRetest, "Run the check again", "Relancer la vérification")                             \
  X(BtnCross, "Cross", "Croix")                                                                \
  X(BtnTriangle, "Triangle", "Triangle")

enum StringId {
#define X(id, en, fr) kStr##id,
  JELLYPS3_STRINGS(X)
#undef X
  kStrCount
};

enum Language { kEnglish, kFrench, kLanguageCount };

const char* tr(Language lang, StringId id);
