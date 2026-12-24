// See rows.h.
#include "menu/rows.h"
#include "menu/menu.h"

const Text pageName[PAGES] = {{"Horizon", "Horizon"}, {"Looks", "Aspect"}, {"Smoothness", "Fluidité"}, {"Interface", "Interface"}, {"Data", "Données"}};
const Text pageTitle[PAGES] = {{"Distant terrain", "Terrain lointain"}, {"Distant looks", "Aspect du lointain"}, {"Smooth motion", "Fluidité"}, {"Interface", "Interface"},
                               {"Data on this computer", "Données sur cet ordinateur"}};
const Row rows[ROWS_COUNT] = {
    {PAGE_TERRAIN, CHOICE, SET_TERRAIN, {"Distant terrain", "Terrain lointain"},
     {"Shows the terrain you have already seen beyond the game's view distance. Kept: saved on disk, apart for each world, "
      "server and dimension. This visit: forgotten when you leave the world.",
      "Affiche au-delà de la distance de vue le terrain que vous avez déjà vu. Conservé : gardé sur le disque, à part pour chaque "
      "monde, serveur et dimension. Cette visite : oublié quand vous quittez le monde."},
     {{"Off", "Désactivé"}, {"This visit", "Cette visite"}, {"Kept", "Conservé"}}},
    {PAGE_TERRAIN, CHOICE, SET_DISTANCE, {"Distance", "Distance"},
     {"How far the terrain you have seen is drawn. Farther takes more graphics memory, and only shows more where you have been.",
      "Jusqu'où le terrain déjà vu est affiché. Plus loin demande plus de mémoire graphique, et ne montre plus que là où vous êtes allé."},
     {{"1,024 blocks", "1 024 blocs"}, {"2,048 blocks", "2 048 blocs"}, {"4,096 blocks", "4 096 blocs"}, {"8,192 blocks", "8 192 blocs"}}},
    {PAGE_TERRAIN, CHOICE, SET_AHEAD, {"Land ahead (solo)", "Terrain d'avance (solo)"},
     {"Makes land you have not seen yet out of the seed of your solo world, this many chunks around you. Adds a small part "
      "to the world's own server, from the next time you open the world. 128 can take 1 GB of the disk. Never in multiplayer.",
      "Crée depuis la graine de votre monde solo le terrain que vous n'avez pas encore vu, sur ce nombre de tronçons autour de "
      "vous. Ajoute un petit module au serveur du monde, dès sa prochaine ouverture. 128 peut prendre 1 Go sur le disque. Jamais en multijoueur."},
     {{"Off", "Désactivé"}, {"16 chunks", "16 tronçons"}, {"32 chunks", "32 tronçons"}, {"64 chunks", "64 tronçons"}, {"128 chunks", "128 tronçons"}}},
    {PAGE_TERRAIN, FACT, FACT_AHEAD, {"Land ahead", "Terrain d'avance"}, SAME(""), {SAME("")}},
    {PAGE_TERRAIN, FACT, FACT_WORLD, {"World", "Monde"}, SAME(""), {SAME("")}},
    {PAGE_TERRAIN, FACT, FACT_HIDE, {"With / without", "Avec / sans"}, SAME(""), {SAME("")}},
    {PAGE_TERRAIN, FACT, FACT_VIEW, {"Compare view", "Vue comparée"}, SAME(""), {SAME("")}},
    {PAGE_LOOKS, CHOICE, SET_DETAIL, {"Distant detail", "Détail au loin"},
     {"How soon the terrain gets coarser with distance. Higher keeps small blocks and leaves farther away, and takes more of the "
      "graphics card. Lower looks simpler and calmer.",
      "À quelle distance le terrain se simplifie. Plus haut garde les petits blocs et les feuilles plus loin, et demande plus à la "
      "carte graphique. Plus bas donne une image plus simple et plus calme."},
     {{"Low", "Bas"}, {"Medium", "Moyen"}, {"High", "Élevé"}, {"Ultra", "Ultra"}}},
    {PAGE_LOOKS, CHOICE, SET_TARGET, {"Automatic detail", "Détail automatique"},
     {"Lowers the distant detail while the game makes fewer frames per second than this, and raises it again when there is "
      "time, up to your choice above. Generated frames do not count.",
      "Baisse le détail au loin tant que le jeu fait moins d'images par seconde que ce nombre, et le remonte quand c'est "
      "possible, jusqu'à votre choix au-dessus. Les images générées ne comptent pas."},
     {{"Off", "Désactivé"}, SAME("30 FPS"), SAME("60 FPS"), SAME("90 FPS"), SAME("120 FPS"), SAME("144 FPS")}},
    {PAGE_LOOKS, SWITCH, SET_SMOOTH, {"Smooth detail changes", "Changements de détail doux"},
     {"Hills and trees melt into their finer or coarser shape instead of jumping to it. Costs a little while you move.",
      "Les collines et les arbres passent en fondu à leur forme plus fine ou plus simple, au lieu de changer d'un coup. "
      "Coûte un peu pendant vos déplacements."}, {SAME("")}},
    {PAGE_LOOKS, SWITCH, SET_WATER, {"Water reflections", "Reflets sur l'eau"},
     {"Distant lakes and seas have waves that reflect the sky and glitter in the sun. Costs next to nothing without water in view.",
      "Les lacs et les mers au loin ont des vagues qui reflètent le ciel et scintillent au soleil. Ne coûte presque rien sans eau en vue."},
     {SAME("")}},
    {PAGE_LOOKS, SWITCH, SET_LIGHTS, {"Distant lights", "Lumières au loin"},
     {"Lava, lamps and torches light up distant places. Lamps in places you saw before this version show once you have been "
      "there again.",
      "La lave, les lampes et les torches éclairent les lieux au loin. Les lampes des lieux vus avant cette version se voient "
      "une fois que vous y êtes retourné."}, {SAME("")}},
    {PAGE_LOOKS, SWITCH, SET_SHADOWS, {"Distant shadows", "Ombres au loin"},
     {"Mountains, hills and forests cast shadows on the distant land, longer in the morning and in the evening. Costs very little.",
      "Les montagnes, les collines et les forêts projettent leur ombre au loin, plus longue le matin et le soir. Coûte très peu."},
     {SAME("")}},
    {PAGE_SMOOTHNESS, CHOICE, SET_FRAMEGEN, {"Frame generation", "Génération d'images"},
     {"NVIDIA DLSS draws pictures between those of the game. Motion looks smoother, but the game does not react faster. "
      "Needs a GeForce RTX 40 or newer, 3x and more an RTX 50.",
      "NVIDIA DLSS ajoute des images entre celles du jeu. Le mouvement paraît plus fluide, mais le jeu ne réagit pas plus vite. "
      "Demande une GeForce RTX 40 ou plus récente, et une RTX 50 à partir de 3x."},
     {{"Off", "Désactivée"}, SAME("2x"), SAME("3x"), SAME("4x"), SAME("5x"), SAME("6x")}},
    {PAGE_SMOOTHNESS, CHOICE, SET_REFLEX, {"NVIDIA Reflex", "NVIDIA Reflex"},
     {"Keeps finished frames from waiting, so that the picture follows your mouse sooner. Boost also keeps the graphics card at "
      "a high clock and uses more power. Always on with frame generation.",
      "Évite que des images prêtes attendent, pour que l'image suive plus tôt la souris. Boost garde aussi la carte graphique à une "
      "fréquence élevée et consomme plus. Toujours actif avec la génération d'images."},
     {{"Off", "Désactivé"}, {"On", "Activé"}, {"On + Boost", "Activé + Boost"}}},
    {PAGE_SMOOTHNESS, FACT, FACT_FRAMES, {"Frames per second", "Images par seconde"}, SAME(""), {SAME("")}},
    {PAGE_SMOOTHNESS, FACT, FACT_STATUS, {"Presentation", "Affichage"}, SAME(""), {SAME("")}},
    {PAGE_INTERFACE, SWITCH, SET_COUNTER, {"Frame counter", "Compteur d'images"},
     {"Frames of the game, frames on the screen, and the slowest hundredth. The bar shows how even they are: the fuller, the smoother.",
      "Images du jeu, images à l'écran, et le centième le plus lent. La barre montre leur régularité : plus elle est pleine, plus c'est fluide."}, {SAME("")}},
    {PAGE_INTERFACE, CHOICE, SET_KEY, {"Menu key", "Touche du menu"},
     {"The key that opens and closes this menu.", "La touche qui ouvre et ferme ce menu."},
     {{"Home", "Début"}, {"Insert", "Inser"}, SAME("F8"), SAME("F10")}},
    {PAGE_INTERFACE, CHOICE, SET_LANGUAGE, {"Language", "Langue"},
     {"The language of this menu.", "La langue de ce menu."},
     {SAME("English"), SAME("Français")}},
    {PAGE_DATA, FACT, FACT_WORLD, {"World", "Monde"}, SAME(""), {SAME("")}},
    {PAGE_DATA, FACT, FACT_HERE, {"Terrain of this world", "Terrain de ce monde"}, SAME(""), {SAME("")}},
    {PAGE_DATA, FACT, FACT_ALL, {"Terrain of all worlds", "Terrain de tous les mondes"}, SAME(""), {SAME("")}},
    {PAGE_DATA, ACTION, ACT_CLEAR, {"Clear this world", "Effacer ce monde"},
     {"Deletes the distant terrain recorded in this world, to free disk space or to start again. Asks first. Your Hytale save "
      "and the other worlds are not touched.",
      "Supprime le terrain lointain enregistré dans ce monde, pour libérer de la place ou repartir de zéro. Demande confirmation. "
      "Votre sauvegarde Hytale et les autres mondes ne sont pas touchés."},
     {{"Clear", "Effacer"}}},
    {PAGE_DATA, ACTION, ACT_COPY, {"Copy the log", "Copier le journal"},
     {"Puts Horizon's log on the clipboard, to paste into a message or a bug report. It leaves out your name, your folders, and "
      "the names of worlds and servers.",
      "Met le journal d'Horizon dans le presse-papiers, à coller dans un message ou un rapport de bug. Il ne contient ni votre nom, "
      "ni vos dossiers, ni les noms des mondes et des serveurs."},
     {{"Copy", "Copier"}}},
};
