#include "Jeu.h"
#include <cstdint>
#include <cassert>
#include <SFML/Graphics.hpp>
#include <iostream>
#include <algorithm>
#include <vector>
#include <memory>
#include <cmath>
#include <functional>
#include "Joueur.h"
#include <string>
#include <optional>

// ============================================================================
// CLASSES DU JEU
// Elles remplacent les anciennes structures declarees dans Jeu::lancer().
// Les attributs sont prives : on demande a l'objet de faire le travail au lieu
// de lire ou de modifier ses donnees depuis l'exterieur (aucun accesseur).
// ============================================================================

// DAW : petit "+100" qui monte
class DawFlottant
{
public:
    DawFlottant(sf::Vector2f position, float debut) : pos(position), t0(debut) {}

    // L'animation dure 1,5 s
    bool estTermine(float now) const { return progression(now) >= 1.f; }

    // Donne a la fonction de dessin la position de depart et l'avancement (0 a 1)
    template <class Dessin>
    void animer(float now, Dessin&& dessin) const { dessin(pos, progression(now)); }

private:
    float progression(float now) const { return std::clamp((now - t0) / 1.5f, 0.f, 1.f); }

    sf::Vector2f pos;
    float t0;
};

// DAW : zone cliquable
class DawZone
{
public:
    DawZone() = default;
    DawZone(int situation, int element, const sf::FloatRect& rectangle)
        : sit(situation), elem(element), r(rectangle) {
    }

    bool contient(sf::Vector2f p) const { return r.contains(p); }
    bool estCible(int situation, int element) const { return sit == situation && elem == element; }
    bool estResolue(const bool* resolue) const { return resolue[sit]; }
    bool estLampeEteinte(const bool* allumee) const { return sit == 2 && !allumee[elem]; }

    // La zone cliquee devient la situation selectionnee
    void selectionner(int& situation, int& element) const { situation = sit; element = elem; }

    template <class Dessin>
    void mettreEnEvidence(Dessin&& dessin) const { dessin(r); }

    // Emplacements possibles du panneau d'action autour de l'objet
    std::vector<sf::Vector2f> positionsPanneau(float w, float h) const
    {
        const float zx = r.position.x, zy = r.position.y, zw = r.size.x, zh = r.size.y;
        const float cx = zx + zw / 2.f, cy = zy + zh / 2.f;
        const float g = 12.f;
        return {
            { zx + zw + g, cy - h / 2.f },  { zx - g - w, cy - h / 2.f },
            { cx - w / 2.f, zy - g - h },   { cx - w / 2.f, zy + zh + g },
            { zx + zw + g, zy },            { zx - g - w, zy },
            { zx + zw + g, zy + zh - h },   { zx - g - w, zy + zh - h },
            { zx, zy - g - h },             { zx + zw - w, zy - g - h },
            { zx, zy + zh + g },            { zx + zw - w, zy + zh + g } };
    }

    float distanceDuCentre(sf::Vector2f p) const
    {
        const float dx = p.x - (r.position.x + r.size.x / 2.f);
        const float dy = p.y - (r.position.y + r.size.y / 2.f);
        return std::sqrt(dx * dx + dy * dy);
    }

    float surfaceCouverte(const sf::FloatRect& autre) const { return aire(autre, r); }

    static float aire(const sf::FloatRect& a, const sf::FloatRect& b)
    {
        const std::optional<sf::FloatRect> i = a.findIntersection(b);
        return i ? i->size.x * i->size.y : 0.f;
    }

private:
    int sit = -1;
    int elem = 0;
    sf::FloatRect r;
};

// DAW : panneau d'action (cadre + un bouton par action)
class DawPanneau
{
public:
    DawPanneau() = default;
    DawPanneau(const sf::FloatRect& rectangle, const std::vector<int>& actions, float yBoutons)
        : cadre(rectangle), slots(actions)
    {
        for (std::size_t i = 0; i < slots.size(); i++)
            boutons.push_back(sf::FloatRect(
                { cadre.position.x + 14.f, cadre.position.y + yBoutons + static_cast<float>(i) * 36.f },
                { cadre.size.x - 28.f, 30.f }));
    }

    bool contient(sf::Vector2f p) const { return cadre.contains(p); }

    // Action du bouton clique, ou -1
    int actionAuPoint(sf::Vector2f p) const
    {
        for (std::size_t i = 0; i < boutons.size(); i++)
            if (boutons[i].contains(p))
                return slots[i];
        return -1;
    }

    template <class Dessin>
    void dessinerCadre(Dessin&& dessin) const
    {
        dessin(cadre.position.x, cadre.position.y, cadre.size.x, cadre.size.y);
    }

    template <class Dessin>
    void dessinerBoutons(Dessin&& dessin) const
    {
        for (std::size_t i = 0; i < boutons.size(); i++)
            dessin(i, boutons[i], slots[i]);
    }

private:
    sf::FloatRect cadre;
    std::vector<sf::FloatRect> boutons;
    std::vector<int> slots;
};

// NQIYA : types d'objets (dessin) et destinations
enum {
    NQ_K_PAPIER = 0, NQ_K_EMBALLAGE, NQ_K_BOUTEILLE, NQ_K_VERRE, NQ_K_TASSE,
    NQ_K_LIVRE, NQ_K_CAHIER, NQ_K_STYLO, NQ_K_REGLE, NQ_K_SURLIGNEUR,
    NQ_K_TSHIRT, NQ_K_JEAN, NQ_K_PULL, NQ_K_CHAUSSETTE, NQ_K_CHEMISE, NQ_K_SHORT,
    NQ_K_OREILLER, NQ_K_COUVERTURE, NQ_K_NB
};
enum {
    NQ_D_OREILLER_A = 0, NQ_D_OREILLER_B, NQ_D_LIT, NQ_D_POUBELLE, NQ_D_PLATEAU,
    NQ_D_ETAGERE, NQ_D_BAC, NQ_D_POT, NQ_D_ARMOIRE, NQ_D_PANIER, NQ_D_NB
};

// NQIYA : objet a ramasser et a ranger
class NqObj
{
public:
    NqObj(int type, int numeroMission, int sousGroupe, float px, float py, float pz,
        float angle, bool estSale, int variationCouleur)
        : kind(type), mission(numeroMission), groupe(sousGroupe), x(px), y(py), z(pz),
        ang(angle), sale(estSale), variante(variationCouleur) {
    }

    bool estEnPlace() const { return etat == 0; }
    bool estRange() const { return etat == 2; }
    bool estRangeDans(int destination) const { return etat == 2 && dest == destination; }
    bool estCouvertureSurLit() const { return kind == NQ_K_COUVERTURE && etat == 2; }
    bool appartientA(int m) const { return mission == m; }
    bool correspondA(int m, int g) const { return mission == m && (g < 0 || g == groupe); }

    // Objet dessine a sa place (ni tenu, ni cache dans un meuble, ni la couverture du lit)
    bool estVisibleSurScene() const
    {
        if (etat == 1) return false;
        if (etat == 2 && (dest == NQ_D_POUBELLE || dest == NQ_D_ARMOIRE ||
            dest == NQ_D_PANIER || dest == NQ_D_POT)) return false;
        return !estCouvertureSurLit();
    }

    void prendre() { etat = 1; }

    // Depot dans une destination ; "place" est nul s'il n'y a pas d'emplacement precis
    void ranger(int destination, int emplacement, const sf::Vector3f* place)
    {
        etat = 2;
        dest = destination;
        slot = emplacement;
        if (place)
        {
            x = place->x;
            y = place->y;
            z = place->z;
            ang = 0.f;
        }
    }

    void devenirMissionCourante(int& courante) const { courante = mission; }

    // Ordre de dessin : de l'arriere vers l'avant
    float profondeur() const { return x + y + z * 0.004f; }

    template <class Projection>
    sf::Vector2f positionEcran(Projection&& iso) const { return iso(x, y, z); }

    // La zone cliquable est une ellipse ; a = position de l'objet a l'ecran
    bool estSous(sf::Vector2f p, sf::Vector2f a) const
    {
        const float rx = HIT_RX[kind] * 1.12f, ry = HIT_RY[kind] * 1.12f;
        const float dx = (p.x - a.x) / rx, dy = (p.y - (a.y - HIT_CY[kind])) / ry;
        return dx * dx + dy * dy <= 1.f;
    }

    template <class Dessin>
    void surligner(sf::Vector2f a, Dessin&& anneau) const
    {
        anneau(a.x, a.y - HIT_CY[kind], HIT_RX[kind] * 0.95f, HIT_RY[kind] * 0.95f);
    }

    template <class Dessin>
    void dessinerEnPlace(sf::Vector2f a, Dessin&& dessin) const
    {
        dessin(kind, variante, sale, a, 1.f, ang, 1.f);
    }

    template <class Dessin>
    void dessinerDansLaMain(sf::Vector2f a, float echelle, Dessin&& dessin) const
    {
        dessin(kind, variante, sale, a, echelle, 0.f, 1.f);
    }

    sf::String nom() const
    {
        static const wchar_t* const NOMS[NQ_K_NB] = {
            L"Papier froiss\u00E9", L"Emballage", L"Bouteille", L"Verre", L"Tasse", L"Livre", L"Cahier",
            L"Stylo", L"R\u00E8gle", L"Surligneur", L"T-shirt", L"Pantalon", L"Pull", L"Chaussette",
            L"Chemise", L"Short", L"Oreiller", L"Couverture" };
        sf::String n(NOMS[kind]);
        if (mission == 3) n += sale ? sf::String(L" (sale)") : sf::String(L" (propre)");
        return n;
    }

    // Ou deposer l'objet (phrase de guidage)
    sf::String ouDeposer() const
    {
        switch (mission)
        {
        case 0: return sf::String(L"dans la poubelle");
        case 1: return sf::String(L"sur le plateau");
        case 2: return groupe == 0 ? sf::String(L"sur l'\u00E9tag\u00E8re")
            : (groupe == 1 ? sf::String(L"dans le bac \u00E0 cahiers du bureau") : sf::String(L"dans le pot \u00E0 crayons"));
        case 3: return sale ? sf::String(L"dans le panier \u00E0 linge") : sf::String(L"dans l'armoire");
        default: return groupe == 0 ? sf::String(L"en haut du lit") : sf::String(L"sur le lit");
        }
    }

    sf::String messageReussite() const
    {
        switch (kind)
        {
        case NQ_K_PAPIER: case NQ_K_EMBALLAGE: case NQ_K_BOUTEILLE: return L"Bien jou\u00E9 ! D\u00E9chet jet\u00E9 \u00E0 la poubelle.";
        case NQ_K_VERRE: case NQ_K_TASSE: return L"Bien jou\u00E9 ! Pos\u00E9 sur le plateau.";
        case NQ_K_LIVRE: return L"Livre rang\u00E9 sur l'\u00E9tag\u00E8re.";
        case NQ_K_CAHIER: return L"Cahier rang\u00E9 dans le bac du bureau.";
        case NQ_K_STYLO: case NQ_K_REGLE: case NQ_K_SURLIGNEUR: return L"Fourniture remise dans le pot \u00E0 crayons.";
        case NQ_K_OREILLER: return L"Oreiller bien plac\u00E9 !";
        case NQ_K_COUVERTURE: return L"Couverture replac\u00E9e : le lit est fait !";
        default: return sale ? L"Linge sale dans le panier !" : L"V\u00EAtement propre rang\u00E9 dans l'armoire !";
        }
    }

    // Couleurs de l'objet une fois range (panier, pot a crayons, poubelle)
    sf::Color couleurDansPanier() const
    {
        return kind == NQ_K_CHAUSSETTE ? sf::Color(238, 236, 226) : (kind == NQ_K_CHEMISE ? sf::Color(226, 214, 176) : sf::Color(170, 150, 96));
    }
    sf::Color couleurDansPot() const
    {
        return kind == NQ_K_STYLO ? sf::Color(50, 90, 200) : (kind == NQ_K_REGLE ? sf::Color(240, 205, 90) : sf::Color(200, 232, 60));
    }
    sf::Color couleurDansPoubelle() const
    {
        return kind == NQ_K_PAPIER ? sf::Color(250, 250, 246) : (kind == NQ_K_EMBALLAGE ? sf::Color(214, 70, 60) : sf::Color(176, 222, 240));
    }

private:
    // zone cliquable (ellipse) de chaque type d'objet : rayons ecran et hauteur du centre
    static constexpr float HIT_RX[NQ_K_NB] = { 15, 18, 22, 11, 12, 22, 20, 18, 20, 14, 22, 20, 24, 16, 24, 20, 26, 28 };
    static constexpr float HIT_RY[NQ_K_NB] = { 12, 12, 12, 16, 14, 14, 14, 9, 9, 9, 16, 17, 17, 14, 17, 14, 16, 18 };
    static constexpr float HIT_CY[NQ_K_NB] = { 8, 6, 6, 12, 10, 6, 5, 4, 3, 4, 4, 4, 4, 4, 4, 4, 8, 6 };

    int kind;         // dessin
    int mission;      // 0..5
    int groupe;       // sous-categorie (voir les destinations)
    float x, y, z;    // position courante : tuiles, tuiles, hauteur en pixels
    float ang;        // rotation d'origine (desordre), en radians
    int etat = 0;     // 0 en place, 1 tenu par la main, 2 range
    int dest = -1;    // destination ou il a ete range (-1 sinon)
    int slot = -1;    // emplacement dans la destination
    bool sale;        // vetement sale
    int variante;     // variante de couleur
};

// NQIYA : zone de poussiere a frotter
class NqZone
{
public:
    NqZone(int numeroMission, int typeZone, float px, float py, float pz,
        float rayonX, float rayonY, float progression, int germe)
        : mission(numeroMission), type(typeZone), x(px), y(py), z(pz),
        rx(rayonX), ry(rayonY), prog(progression), graine(germe) {
    }

    bool appartientA(int m) const { return mission == m; }
    bool estNettoyee() const { return prog >= 1.f; }
    void devenirMissionCourante(int& courante) const { courante = mission; }
    void frotter(float quantite) { prog += quantite; }

    // Bloque la progression a 100 % ; vrai quand la zone est propre
    bool terminerSiPropre()
    {
        if (prog < 1.f) return false;
        prog = 1.f;
        return true;
    }

    template <class Projection, class Enveloppe>
    std::vector<sf::Vector2f> polygone(Projection&& iso, Enveloppe&& hull) const
    {
        return hull({ iso(x - rx, y - ry, z), iso(x + rx, y - ry, z),
            iso(x + rx, y + ry, z), iso(x - rx, y + ry, z) });
    }

    // Poussiere qui s'efface progressivement
    template <class Projection, class Ellipse>
    void dessiner(int typeVoulu, Projection&& iso, Ellipse&& ellipse) const
    {
        if (type != typeVoulu) return;
        const float f = 1.f - prog;
        if (f <= 0.f) return;
        unsigned int g = static_cast<unsigned int>(graine) * 2654435761u;
        auto al = [&]() -> float { g = g * 1664525u + 1013904223u; return static_cast<float>((g >> 8) & 0xFFFFu) / 65535.f; };
        const int n = 6;
        for (int i = 0; i < n; i++)
        {
            const float dx = (al() - 0.5f) * 2.f * rx * 0.85f, dy = (al() - 0.5f) * 2.f * ry * 0.85f;
            const sf::Vector2f p = iso(x + dx, y + dy, z);
            const float taille = (6.f + 8.f * al()) * (0.35f + 0.65f * f);
            ellipse(p.x, p.y, taille, taille * 0.5f, sf::Color(176, 168, 152, static_cast<std::uint8_t>(static_cast<int>(165 * f))), 12);
            ellipse(p.x, p.y - 0.5f, taille * 0.5f, taille * 0.25f, sf::Color(206, 200, 186, static_cast<std::uint8_t>(static_cast<int>(150 * f))), 10);
        }
    }

private:
    int mission;
    int type;
    float x, y, z, rx, ry;
    float prog;
    int graine;
};

// NQIYA : endroit ou l'on depose les objets
class NqDest
{
public:
    NqDest() = default;
    NqDest(int numeroMission, int sousGroupe, int capacite,
        const std::vector<sf::Vector2f>& polygone, const std::vector<sf::Vector3f>& places)
        : mission(numeroMission), groupe(sousGroupe), cap(capacite), poly(polygone), slots(places) {
    }

    bool accepte(const NqObj& o) const { return o.correspondA(mission, groupe) && nb < cap; }
    bool estPleinePour(const NqObj& o) const { return o.appartientA(mission) && nb >= cap; }

    // Range l'objet et compte une place occupee
    void recevoir(NqObj& o, int id)
    {
        const bool placePrecise = static_cast<std::size_t>(nb) < slots.size();
        o.ranger(id, nb, placePrecise ? &slots[static_cast<std::size_t>(nb)] : nullptr);
        nb++;
    }

    template <class Test>
    bool contient(sf::Vector2f p, Test&& dansPoly) const { return dansPoly(p, poly); }

    template <class Dessin>
    void surligner(Dessin&& dessin) const { dessin(poly); }

private:
    int mission = 0;
    int groupe = 0;
    int cap = 0;
    int nb = 0;
    std::vector<sf::Vector2f> poly;     // hitbox ecran (convexe)
    std::vector<sf::Vector3f> slots;    // emplacements (x, y, z)
};

// NQIYA : etincelle
class NqPart
{
public:
    NqPart(sf::Vector2f position, sf::Vector2f vitesse, float debut, float duree,
        sf::Color couleur, float grandeur)
        : pos(position), vit(vitesse), t0(debut), dur(duree), col(couleur), taille(grandeur) {
    }

    bool estExpiree(float now) const { return now - t0 > dur; }

    template <class Dessin>
    void dessiner(float now, Dessin&& dessin) const
    {
        const float t = now - t0;
        if (t < 0.f || t > dur) return;
        const float u = t / dur;
        const sf::Vector2f c(pos.x + vit.x * t, pos.y + vit.y * t + 60.f * t * t);
        const float r = taille * (1.f - 0.5f * u);
        dessin(c, r, col, u);
    }

private:
    sf::Vector2f pos, vit;
    float t0;
    float dur;
    sf::Color col;
    float taille;
};

// NQIYA : texte "+1" qui monte
class NqFlot
{
public:
    NqFlot(sf::Vector2f position, float debut, const sf::String& texte, sf::Color couleur)
        : pos(position), t0(debut), txt(texte), col(couleur) {
    }

    bool estExpire(float now) const { return now - t0 > 1.1f; }

    template <class Dessin>
    void dessiner(float now, Dessin&& dessin) const
    {
        const float u = (now - t0) / 1.1f;
        dessin(txt, pos.x, pos.y - 40.f * u, col, u);
    }

private:
    sf::Vector2f pos;
    float t0;
    sf::String txt;
    sf::Color col;
};

Jeu::Jeu()
{
}

void Jeu::lancer()
{

    // 1. FENETRE ET VARIABLES D'ETAT

    // Numero du stage choisi : 0 = aucun, 1 = NQIYA, 2 = QATRA, 3 = TRI9, 4 = DAW
    int stageChoisi = 0;

    // Creation de la fenetre 1000x650
    sf::RenderWindow window(
        sf::VideoMode({ 1000, 650 }),
        "KHTWA"
    );

    Joueur joueur;

    // Le curseur Windows est visible au demarrage (menus).
    // Il est cache seulement pendant un stage (voir section 9, etape B).
    window.setMouseCursorVisible(true);
    bool curseurWindowsVisible = true;

    // Limite a 60 images par seconde
    window.setFramerateLimit(60);

    // true = on affiche le menu START
    bool menuActif = true;
    // true = on affiche le menu de choix des stages
    bool menuActifn9iya = true;
    // true = on affiche l'ecran final de sensibilisation (apres le dernier stage)
    bool ecranFinal = false;

    // Horloge des animations des menus (n'influence pas le jeu)
    sf::Clock horlogeMenu;


    // Boutons (rectangles cliquables)


    // Bouton START du premier menu
    sf::RectangleShape bouton({ 300.f, 65.f });
    bouton.setPosition({ 350.f, 290.f });
    bouton.setFillColor(sf::Color(65, 150, 125));

    // Bouton stage NQIYA (vert)
    sf::RectangleShape boutonNqiya({ 200.f, 100.f });
    boutonNqiya.setPosition({ 200.f, 220.f });
    boutonNqiya.setFillColor(sf::Color(65, 150, 125));

    // Bouton stage QATRA (bleu)
    sf::RectangleShape boutonQatra({ 200.f, 100.f });
    boutonQatra.setPosition({ 550.f, 220.f });
    boutonQatra.setFillColor(sf::Color(60, 130, 190));

    // Bouton stage TRI9 SALAMA (orange)
    sf::RectangleShape boutonTri9({ 200.f, 100.f });
    boutonTri9.setPosition({ 200.f, 380.f });
    boutonTri9.setFillColor(sf::Color(220, 145, 65));

    // Bouton stage DAW (violet)
    sf::RectangleShape boutonDaw({ 200.f, 100.f });
    boutonDaw.setPosition({ 550.f, 380.f });
    boutonDaw.setFillColor(sf::Color(145, 105, 180));



    // 2. POLICE ET TEXTES DES BOUTONS


    // Chargement de la police (si elle manque, on arrete le jeu)
    sf::Font font;

    if (!font.openFromFile("assets/fonts/SEGOEUI.TTF"))
    {
        std::cout << "Erreur : police introuvable !" << std::endl;
        return;
    }

    // Texte de chaque bouton (taille 30, blanc)
    sf::Text nomDuTexte(font, "START", 30);
    nomDuTexte.setFillColor(sf::Color::White);

    sf::Text texteNqiya(font, L"Mission\nPropret\u00E9", 28);
    texteNqiya.setFillColor(sf::Color::White);

    sf::Text texteQatra(font, L"Mission\nGoutte", 28);
    texteQatra.setFillColor(sf::Color::White);

    sf::Text texteTri9(font, L"Mission\nRoute S\u00FBre", 28);
    texteTri9.setFillColor(sf::Color::White);

    sf::Text texteDaw(font, L"Mission\n\u00C9nergie", 28);
    texteDaw.setFillColor(sf::Color::White);



    // 4. CENTRAGE DES TEXTES DES BOUTONS
    //    Principe : on met l'origine du texte en son centre,
    //    puis on place le texte au centre du bouton.


    // Texte START
    sf::FloatRect limitesTexte = nomDuTexte.getLocalBounds();
    nomDuTexte.setOrigin({
        limitesTexte.position.x + limitesTexte.size.x / 2.f,
        limitesTexte.position.y + limitesTexte.size.y / 2.f
        });
    nomDuTexte.setPosition({
        350.f + 300.f / 2.f,
        290.f + 65.f / 2.f
        });

    // Texte NQIYA
    sf::FloatRect limitesNqiya = texteNqiya.getLocalBounds();
    texteNqiya.setOrigin({
        limitesNqiya.position.x + limitesNqiya.size.x / 2.f,
        limitesNqiya.position.y + limitesNqiya.size.y / 2.f
        });
    texteNqiya.setPosition({ 300.f, 270.f });

    // Texte QATRA
    sf::FloatRect limitesQatra = texteQatra.getLocalBounds();
    texteQatra.setOrigin({
        limitesQatra.position.x + limitesQatra.size.x / 2.f,
        limitesQatra.position.y + limitesQatra.size.y / 2.f
        });
    texteQatra.setPosition({ 650.f, 270.f });

    // Texte TRI9 SALAMA
    sf::FloatRect limitesTri9 = texteTri9.getLocalBounds();
    texteTri9.setOrigin({
        limitesTri9.position.x + limitesTri9.size.x / 2.f,
        limitesTri9.position.y + limitesTri9.size.y / 2.f
        });
    texteTri9.setPosition({ 300.f, 430.f });

    // Texte DAW
    sf::FloatRect limitesDaw = texteDaw.getLocalBounds();
    texteDaw.setOrigin({
        limitesDaw.position.x + limitesDaw.size.x / 2.f,
        limitesDaw.position.y + limitesDaw.size.y / 2.f
        });
    texteDaw.setPosition({ 650.f, 430.f });



    // 5. DECOR DU MENU (commun au menu START et au menu des stages)


    // Fond degrade en 3 bandes : bleu nuit -> violet -> rose chaud a l'horizon
    sf::VertexArray fondMenu(sf::PrimitiveType::TriangleStrip, 6);
    fondMenu[0].position = { 0.f, 0.f };      fondMenu[0].color = sf::Color(12, 8, 44);
    fondMenu[1].position = { 1000.f, 0.f };   fondMenu[1].color = sf::Color(12, 8, 44);
    fondMenu[2].position = { 0.f, 330.f };    fondMenu[2].color = sf::Color(66, 22, 118);
    fondMenu[3].position = { 1000.f, 330.f }; fondMenu[3].color = sf::Color(66, 22, 118);
    fondMenu[4].position = { 0.f, 650.f };    fondMenu[4].color = sf::Color(188, 52, 128);
    fondMenu[5].position = { 1000.f, 650.f }; fondMenu[5].color = sf::Color(188, 52, 128);

    // 40 etoiles (petits cercles blancs de tailles et transparences variees)
    sf::CircleShape etoile[40];
    for (int i = 0; i < 40; i++)
    {
        etoile[i].setRadius(1.f + (i % 3));
        etoile[i].setPosition({ float((i * 137) % 1000), float((i * 89) % 650) });
        etoile[i].setFillColor(sf::Color(255, 255, 255, 60 + (i % 5) * 30));
    }

    // Deux grands cercles transparents (lueurs de couleur dans le fond)
    sf::CircleShape orbe1(180.f);
    orbe1.setPosition({ -80.f, 380.f });
    orbe1.setFillColor(sf::Color(0, 220, 200, 34));

    sf::CircleShape orbe2(150.f);
    orbe2.setPosition({ 780.f, -60.f });
    orbe2.setFillColor(sf::Color(255, 60, 170, 40));

    // Titre "KHTWA" : d'abord son ombre (noire, un peu decalee)
    sf::Text titreMenuOmbre(font, "KHTWA", 100);
    titreMenuOmbre.setStyle(sf::Text::Bold);
    titreMenuOmbre.setFillColor(sf::Color(0, 0, 0, 120));
    sf::FloatRect lmo = titreMenuOmbre.getLocalBounds();
    titreMenuOmbre.setOrigin({ lmo.position.x + lmo.size.x / 2.f, lmo.position.y + lmo.size.y / 2.f });
    titreMenuOmbre.setPosition({ 506.f, 126.f });

    // Titre "KHTWA" : le vrai texte (dore avec contour vert)
    sf::Text titreMenu(font, "KHTWA", 100);
    titreMenu.setStyle(sf::Text::Bold);
    titreMenu.setFillColor(sf::Color(255, 215, 90));
    titreMenu.setOutlineThickness(3.f);
    titreMenu.setOutlineColor(sf::Color(40, 110, 90));
    sf::FloatRect lm = titreMenu.getLocalBounds();
    titreMenu.setOrigin({ lm.position.x + lm.size.x / 2.f, lm.position.y + lm.size.y / 2.f });
    titreMenu.setPosition({ 500.f, 120.f });

    // Sous-titre du menu START
    sf::Text sousTitreMenu(font, "PROTEGEONS NOTRE ENVIRONNEMENT", 20);
    sousTitreMenu.setFillColor(sf::Color(215, 222, 245));
    sf::FloatRect lsm = sousTitreMenu.getLocalBounds();
    sousTitreMenu.setOrigin({ lsm.position.x + lsm.size.x / 2.f, lsm.position.y + lsm.size.y / 2.f });
    sousTitreMenu.setPosition({ 500.f, 185.f });

    // Titre du menu des stages
    sf::Text titreStages(font, "CHOISIS TON STAGE", 40);
    titreStages.setStyle(sf::Text::Bold);
    titreStages.setFillColor(sf::Color::White);
    titreStages.setOutlineThickness(2.f);
    titreStages.setOutlineColor(sf::Color(40, 20, 70));
    sf::FloatRect lts = titreStages.getLocalBounds();
    titreStages.setOrigin({ lts.position.x + lts.size.x / 2.f, lts.position.y + lts.size.y / 2.f });
    titreStages.setPosition({ 500.f, 110.f });

    // Petit triangle "play" a gauche du bouton START
    sf::CircleShape triangleStart(14.f, 3);
    triangleStart.setOrigin({ 14.f, 14.f });
    triangleStart.setRotation(sf::degrees(90.f));
    triangleStart.setPosition({ 400.f, 322.f });
    triangleStart.setFillColor(sf::Color::White);



    // 6. FONCTION POUR DESSINER UN BOUTON (style arcade / jeu video)


    auto dessinerBouton = [&](sf::RectangleShape& b, sf::Color base, sf::Text& t, sf::Vector2f souris)
        {
            // La souris est-elle sur le bouton ?
            bool survol = b.getGlobalBounds().contains(souris);
            const float tt = horlogeMenu.getElapsedTime().asSeconds();
            const float levee = survol ? -4.f : 0.f;
            const float zoom = survol ? 1.04f + 0.012f * std::sin(tt * 10.f) : 1.f;
            const sf::Color noir(18, 8, 40);

            // Outil : assombrit / eclaircit une couleur (k < 1 = plus sombre)
            auto teinte = [](sf::Color c, float k, std::uint8_t a = 255)
                {
                    return sf::Color(
                        static_cast<std::uint8_t>(std::clamp(c.r * k, 0.f, 255.f)),
                        static_cast<std::uint8_t>(std::clamp(c.g * k, 0.f, 255.f)),
                        static_cast<std::uint8_t>(std::clamp(c.b * k, 0.f, 255.f)),
                        a);
                };

            const sf::Vector2f taille = b.getSize() * zoom;
            const sf::Vector2f centre = b.getPosition() + b.getSize() / 2.f;
            const sf::Vector2f coin(centre.x - taille.x / 2.f, centre.y - taille.y / 2.f);

            // Halo lumineux autour du bouton (seulement au survol)
            if (survol)
            {
                for (int g = 0; g < 2; g++)
                {
                    sf::RectangleShape halo({ taille.x + 14.f + g * 12.f, taille.y + 14.f + g * 12.f });
                    halo.setPosition({ coin.x - 7.f - g * 6.f, coin.y + levee - 7.f - g * 6.f });
                    halo.setFillColor(teinte(base, 1.5f, g == 0 ? 55 : 28));
                    window.draw(halo);
                }
            }

            // Dalle 3D (sous le bouton)
            sf::RectangleShape dalle(taille);
            dalle.setPosition({ coin.x, coin.y + 9.f });
            dalle.setFillColor(teinte(base, 0.45f));
            dalle.setOutlineThickness(4.f);
            dalle.setOutlineColor(noir);
            window.draw(dalle);

            // Face du bouton
            sf::RectangleShape face(taille);
            face.setPosition({ coin.x, coin.y + levee });
            face.setFillColor(survol ? teinte(base, 1.15f) : base);
            face.setOutlineThickness(4.f);
            face.setOutlineColor(noir);
            window.draw(face);

            // Reflet clair sur le haut
            sf::RectangleShape brillance({ taille.x - 8.f, taille.y * 0.38f });
            brillance.setPosition({ coin.x + 4.f, coin.y + levee + 4.f });
            brillance.setFillColor(sf::Color(255, 255, 255, 55));
            window.draw(brillance);

            // Bande sombre en bas (volume)
            sf::RectangleShape basSombre({ taille.x - 8.f, 10.f });
            basSombre.setPosition({ coin.x + 4.f, coin.y + levee + taille.y - 14.f });
            basSombre.setFillColor(sf::Color(0, 0, 0, 40));
            window.draw(basSombre);

            // Reflet qui balaie le bouton (seulement au survol)
            if (survol)
            {
                float sx = coin.x + 4.f + std::fmod(tt * 1.3f, 1.f) * (taille.x - 34.f);
                float y0 = coin.y + levee + 4.f;
                float y1 = coin.y + levee + taille.y - 4.f;
                sf::ConvexShape eclat(4);
                eclat.setPoint(0, { sx + 14.f, y0 });
                eclat.setPoint(1, { sx + 28.f, y0 });
                eclat.setPoint(2, { sx + 14.f, y1 });
                eclat.setPoint(3, { sx, y1 });
                eclat.setFillColor(sf::Color(255, 255, 255, 60));
                window.draw(eclat);
            }

            // 4 petits carres (losanges) dans les coins
            for (int a = 0; a < 2; a++)
                for (int k = 0; k < 2; k++)
                {
                    sf::RectangleShape p({ 6.f, 6.f });
                    p.setOrigin({ 3.f, 3.f });
                    p.setRotation(sf::degrees(45.f));
                    p.setPosition({
                        a == 0 ? coin.x + 12.f : coin.x + taille.x - 12.f,
                        (k == 0 ? coin.y + 12.f : coin.y + taille.y - 12.f) + levee });
                    p.setFillColor(survol ? sf::Color(255, 225, 90) : sf::Color(255, 255, 255, 130));
                    window.draw(p);
                }

            // Texte : ombre + texte avec contour sombre
            sf::Text ombreT = t;
            ombreT.setScale({ zoom, zoom });
            ombreT.move({ 0.f, levee + 3.f });
            ombreT.setFillColor(sf::Color(0, 0, 0, 120));
            ombreT.setOutlineThickness(3.f);
            ombreT.setOutlineColor(sf::Color(0, 0, 0, 120));
            window.draw(ombreT);

            sf::Text txt = t;
            txt.setScale({ zoom, zoom });
            txt.move({ 0.f, levee });
            txt.setFillColor(sf::Color::White);
            txt.setOutlineThickness(3.f);
            txt.setOutlineColor(noir);
            window.draw(txt);
        };



    sf::Clock chronoStage;       // relance quand on entre dans NQIYA (sert au resultat final)

    // Centre un texte sur un point (meme principe que tes autres textes)
    auto centrerTexte = [](sf::Text& t, sf::Vector2f centre)
        {
            sf::FloatRect l = t.getLocalBounds();
            t.setOrigin({ l.position.x + l.size.x / 2.f, l.position.y + l.size.y / 2.f });
            t.setPosition(centre);
        };

    // ---- Boutons de l'ecran de victoire (sous le temps, a cote l'un de l'autre) ----
    sf::RectangleShape boutonSuivant({ 240.f, 50.f });
    boutonSuivant.setPosition({ 245.f, 410.f });
    boutonSuivant.setFillColor(sf::Color(65, 150, 125));            // vert

    sf::RectangleShape boutonMenuPrincipal({ 240.f, 50.f });
    boutonMenuPrincipal.setPosition({ 525.f, 410.f });
    boutonMenuPrincipal.setFillColor(sf::Color(60, 130, 190));      // bleu

    sf::Text texteSuivant(font, "STAGE SUIVANT", 20);
    texteSuivant.setFillColor(sf::Color::White);
    centrerTexte(texteSuivant, { 365.f, 435.f });                   // centre du bouton

    sf::Text texteMenuPrincipal(font, "MENU PRINCIPAL", 20);
    texteMenuPrincipal.setFillColor(sf::Color::White);
    centrerTexte(texteMenuPrincipal, { 645.f, 435.f });             // centre du bouton

    // ---- QATRA : etat des scenes (declare ICI, avant reinitialiserQatra) ----
    int situationsCorrigees = 0;            // nombre de scenes corrigees
    const int totalSituations = 4;          // nombre total de scenes

    // FIN DE QATRA : true quand les 4 situations sont corrigees (ecran de victoire bleu)
    bool qatraTermine = false;
    float qatraTempsFin = 0.f;              // instant (chrono) de la derniere correction

    // Le panneau apparait 1,6 s apres la derniere correction (pour voir l'effet de reussite)
    auto qatraPanneauVisible = [&]() -> bool
        {
            return qatraTermine
                && (chronoStage.getElapsedTime().asSeconds() - qatraTempsFin >= 1.6f);
        };

    // SCENE 1 salle de bain
    bool sdbCorrigee = false;               // douche eteinte ?
    float sdbTempsArret = 0.f;              // instant (chrono) ou la douche a ete eteinte

    // SCENE 2 cuisine
    bool cuisineCorrigee = false;           // fuite du robinet arretee ?
    float cuisineTempsArret = 0.f;          // instant (chrono) de la reparation

    // SCENE 3 jardin : le bec du tuyau se deplace (coordonnees DE LA SCENE)
    const sf::Vector2f jardinBase(366.f, 145.f);          // bout fixe du tuyau (en haut du piquet)
    const sf::Vector2f jardinBecDepart(346.f, 147.5f);    // position de depart du bec (= decor d'origine)
    sf::Vector2f jardinBec = jardinBecDepart;             // position actuelle du bec
    sf::Vector2f jardinDecalage(0.f, 0.f);                // ecart souris -> bec au moment de la saisie
    bool jardinTient = false;               // le bec est-il saisi par la main ?
    bool jardinCorrigee = false;            // fleurs arrosees ?
    float jardinTempsArret = 0.f;           // instant (chrono) de la reussite
    float jardinDebutZone = -1.f;           // instant ou le jet est arrive sur les fleurs (-1 = pas dessus)
    const sf::FloatRect jardinFleurs({ 16.f, 188.f }, { 168.f, 66.f });   // le massif de fleurs
    const sf::FloatRect jardinTerre({ 216.f, 186.f }, { 138.f, 72.f });   // la terre nue

    // Direction du bec : de la base du tuyau vers le bec (vecteur de longueur 1)
    auto jardinDir = [&]() -> sf::Vector2f
        {
            sf::Vector2f d = jardinBec - jardinBase;
            float l = std::sqrt(d.x * d.x + d.y * d.y);
            if (l < 1.f)
                return sf::Vector2f(-1.f, 0.f);
            return d / l;
        };

    // Vitesse de depart du jet : la direction du bec, un peu penchee vers le bas.
    // Au depart elle vaut environ (-54, 16), comme l'ancien jet du decor.
    auto jardinVitesse = [&]() -> sf::Vector2f
        {
            sf::Vector2f d = jardinDir();
            d.y += 0.16f;
            float l = std::sqrt(d.x * d.x + d.y * d.y);
            return d / l * 56.3f;
        };

    // SCENE 4 garage
    bool garageTuyauArrete = false;         // etape 1 : tuyau arrete ?
    float garageTempsTuyau = 0.f;           // instant de l'arret du tuyau
    bool garageCorrigee = false;            // etape 2 : seau utilise ? (= scene terminee)
    float garageTempsSeau = 0.f;            // instant ou le seau a ete utilise

    // Demarrage de QATRA : remet tout a zero (chrono, score, 4 scenes).
    auto reinitialiserQatra = [&]()
        {
            chronoStage.restart();
            situationsCorrigees = 0;
            qatraTermine = false;
            qatraTempsFin = 0.f;
            sdbCorrigee = false;
            sdbTempsArret = 0.f;
            cuisineCorrigee = false;
            cuisineTempsArret = 0.f;
            jardinBec = jardinBecDepart;
            jardinDecalage = sf::Vector2f(0.f, 0.f);
            jardinTient = false;
            jardinCorrigee = false;
            jardinTempsArret = 0.f;
            jardinDebutZone = -1.f;
            garageTuyauArrete = false;
            garageTempsTuyau = 0.f;
            garageCorrigee = false;
            garageTempsSeau = 0.f;
        };

    // QATRA : DECOR VISUEL (4 scenes) + HUD
    //
    // Chaque scene est dessinee dans sa propre "vue" de 500 x 283 :
    //  - les coordonnees des scenes vont de (0,0) a (500,283)
    //  - la vue est limitee a son quart d'ecran, donc rien ne deborde

    auto alpha = [](float v)
        {
            return static_cast<std::uint8_t>(std::clamp(v, 0.f, 255.f));
        };

    // Rectangle (x, y, largeur, hauteur, couleur, rotation en degres)
    auto qR = [&](float x, float y, float w, float h, sf::Color c, float rot = 0.f)
        {
            sf::RectangleShape s({ w, h });
            s.setPosition({ x, y });
            s.setFillColor(c);
            s.setRotation(sf::degrees(rot));
            window.draw(s);
        };

    // Cercle / ellipse (centre cx,cy ; rayon ; etirement sx,sy ; nombre de points)
    auto qC = [&](float cx, float cy, float r, sf::Color c,
        float sx = 1.f, float sy = 1.f, std::size_t pts = 30)
        {
            sf::CircleShape s(r, pts);
            s.setOrigin({ r, r });
            s.setPosition({ cx, cy });
            s.setScale({ sx, sy });
            s.setFillColor(c);
            window.draw(s);
        };

    // Anneau (cercle vide avec contour) : ondulations, anses, tuyau enroule
    auto qRing = [&](float cx, float cy, float r, float ep, sf::Color c,
        float sx = 1.f, float sy = 1.f)
        {
            sf::CircleShape s(r, 36);
            s.setOrigin({ r, r });
            s.setPosition({ cx, cy });
            s.setScale({ sx, sy });
            s.setFillColor(sf::Color::Transparent);
            s.setOutlineThickness(ep);
            s.setOutlineColor(c);
            window.draw(s);
        };

    // Polygone quelconque (voiture, seau, toits...)
    auto qP = [&](std::initializer_list<sf::Vector2f> pts, sf::Color c)
        {
            sf::ConvexShape s(pts.size());
            std::size_t i = 0;
            for (const sf::Vector2f& p : pts)
                s.setPoint(i++, p);
            s.setFillColor(c);
            window.draw(s);
        };

    // Zellige : fond (a) + carreaux (b) un sur deux avec un petit losange (etoile)
    auto qZel = [&](float x, float y, float w, float h,
        sf::Color a, sf::Color b, sf::Color etoile)
        {
            const float T = 16.f;
            qR(x, y, w, h, a);
            for (int j = 0; j * T < h; j++)
                for (int i = 0; i * T < w; i++)
                {
                    if ((i + j) % 2 != 0)
                        continue;
                    float tx = x + i * T;
                    float ty = y + j * T;
                    qR(tx, ty, std::min(T, x + w - tx), std::min(T, y + h - ty), b);
                    qC(tx + T / 2.f, ty + T / 2.f, 5.f, etoile, 1.f, 1.f, 4);
                }
        };

    // Etiquette discrete du coin de chaque scene
    auto qLabel = [&](const sf::String& s)
        {
            sf::Text t(font, s, 13);
            t.setStyle(sf::Text::Bold);
            t.setFillColor(sf::Color::White);
            sf::FloatRect b = t.getLocalBounds();
            float w = b.size.x + 28.f;
            qR(10.f, 8.f, w, 22.f, sf::Color(20, 45, 100, 205));
            qR(10.f, 8.f, 4.f, 22.f, sf::Color(60, 130, 220));
            qR(10.f, 29.f, w, 1.5f, sf::Color(240, 200, 90, 200));
            t.setPosition({ 22.f - b.position.x, 11.f });
            window.draw(t);
        };

    // Couleurs communes aux 4 scenes
    const sf::Color MUR(250, 241, 222);          // creme chaud
    const sf::Color EMERAUDE(45, 85, 175);   // bleu Majorelle (le nom reste, pour ne rien casser)
    const sf::Color TURQUOISE(45, 170, 175);
    const sf::Color OR(220, 175, 60);
    const sf::Color CHROME(200, 205, 212);
    const sf::Color EAU(130, 200, 240);
    const sf::Color CIEL(178, 226, 242);
    const sf::Color TERRACOTTA(204, 110, 70);


    // EFFET "EAU ECONOMISEE" reutilisable (cuisine, jardin, garage).
    //   u = secondes ecoulees depuis la reussite
    //   ax, ay = point d'ou partent les 2 ondes vertes
    //   bx, by = centre du badge vert avec la coche

    auto qSucces = [&](float u, float ax, float ay, float bx, float by)
        {
            // 2 ondes vertes qui s'agrandissent et s'effacent
            for (int k = 0; k < 2; k++)
            {
                float v = (u - k * 0.35f) / 1.2f;       // 0 -> 1 pendant 1,2 s
                if (v > 0.f && v < 1.f)
                    qRing(ax, ay, 20.f + v * 60.f, 3.f,
                        sf::Color(90, 210, 120, alpha(220.f * (1.f - v))), 1.f, 0.3f);
            }

            // Badge vert qui apparait en grandissant (0,4 s) puis flotte doucement
            float pop = std::min(1.f, u / 0.4f);
            float yb = by + 3.f * std::sin(u * 3.f);
            qC(bx, yb, 27.f * pop, sf::Color(255, 255, 255, 210));
            qC(bx, yb, 23.f * pop, sf::Color(60, 190, 110));
            if (pop >= 1.f)
            {
                // Coche : 2 traits (petit vers le bas, grand vers le haut)
                qR(bx - 10.f, yb - 1.f, 10.f, 4.f, sf::Color::White, 45.f);
                qR(bx - 4.f, yb + 7.f, 19.f, 4.f, sf::Color::White, -50.f);
            }

            // Etincelles qui tournent autour du badge et scintillent
            for (int i = 0; i < 6; i++)
            {
                float ang = i * 1.047f + u * 1.5f;
                float rr = 42.f + 6.f * std::sin(u * 4.f + i);
                float tw = std::fabs(std::sin(u * 5.f + i));
                qC(bx + rr * std::cos(ang), yb + rr * std::sin(ang) * 0.8f,
                    2.f + 3.f * tw, sf::Color(255, 240, 160, alpha(120.f + 135.f * tw)),
                    1.f, 1.f, 4);
            }
        };


    // SCENE 1 : SALLE DE BAIN (douche qui coule, personne dedans)

    auto dessinerSalleDeBain = [&](float t)
        {
            // Mur creme + lueur de lumiere du jour
            qR(0.f, 0.f, 500.f, 283.f, MUR);
            qR(0.f, 0.f, 500.f, 130.f, sf::Color(255, 240, 200, 40));

            // Lambris zellige (turquoise / creme) + filets or et emeraude
            qZel(0.f, 152.f, 500.f, 84.f, sf::Color(70, 140, 215),
                sf::Color(245, 238, 220), EMERAUDE);
            qR(0.f, 146.f, 500.f, 5.f, OR);
            qR(0.f, 151.f, 500.f, 3.f, EMERAUDE);

            // Sol en pierre claire avec joints
            qR(0.f, 236.f, 500.f, 47.f, sf::Color(222, 208, 184));
            qR(0.f, 232.f, 500.f, 5.f, sf::Color(236, 228, 210));
            for (int i = 0; i < 10; i++)
                qR(i * 50.f, 237.f, 2.f, 46.f, sf::Color(200, 186, 162));
            qR(0.f, 259.f, 500.f, 2.f, sf::Color(200, 186, 162));

            // Fenetre en arc (emeraude) + faisceau de lumiere
            qR(232.f, 60.f, 74.f, 78.f, EMERAUDE);
            qC(269.f, 60.f, 37.f, EMERAUDE, 1.f, 1.f, 40);
            qR(238.f, 62.f, 62.f, 72.f, CIEL);
            qC(269.f, 62.f, 31.f, CIEL, 1.f, 1.f, 40);
            qR(268.f, 31.f, 3.f, 103.f, EMERAUDE);
            qR(238.f, 94.f, 62.f, 3.f, EMERAUDE);
            qP({ { 240.f, 138.f }, { 300.f, 138.f }, { 380.f, 236.f }, { 250.f, 236.f } },
                sf::Color(255, 240, 180, 30));

            // ---------------- Toilettes ----------------
            qC(78.f, 238.f, 44.f, sf::Color(0, 0, 0, 40), 1.f, 0.14f);
            qR(36.f, 132.f, 38.f, 58.f, sf::Color(248, 248, 245));       // reservoir
            qR(36.f, 132.f, 5.f, 58.f, sf::Color(228, 230, 230));
            qR(33.f, 126.f, 44.f, 8.f, sf::Color(238, 238, 234));        // couvercle
            qC(55.f, 126.f, 4.f, CHROME);                                // bouton de chasse
            qR(54.f, 208.f, 36.f, 28.f, sf::Color(244, 244, 240));       // pied
            qC(80.f, 200.f, 40.f, sf::Color(250, 250, 247), 1.f, 0.5f, 36);   // cuvette
            qC(80.f, 193.f, 36.f, sf::Color(236, 238, 236), 1.f, 0.28f, 36);  // lunette
            qC(82.f, 193.f, 24.f, sf::Color(170, 215, 225), 1.f, 0.2f, 36);

            // ---------------- Lavabo sur pied + miroir en arc ----------------
            qR(142.f, 60.f, 64.f, 64.f, OR);
            qC(174.f, 60.f, 32.f, OR, 1.f, 1.f, 40);
            qR(146.f, 62.f, 56.f, 60.f, sf::Color(205, 236, 240));
            qC(174.f, 62.f, 28.f, sf::Color(205, 236, 240), 1.f, 1.f, 40);
            qR(152.f, 70.f, 5.f, 40.f, sf::Color(255, 255, 255, 100));
            qC(174.f, 238.f, 40.f, sf::Color(0, 0, 0, 35), 1.f, 0.12f);
            qR(166.f, 168.f, 16.f, 66.f, sf::Color(244, 244, 240));      // pied
            qC(174.f, 158.f, 36.f, sf::Color(250, 250, 247), 1.f, 0.34f, 36);   // vasque
            qC(174.f, 155.f, 28.f, sf::Color(205, 230, 236), 1.f, 0.22f, 36);
            qR(172.f, 136.f, 5.f, 16.f, CHROME);                         // robinet
            qR(165.f, 133.f, 20.f, 4.f, CHROME);

            // Plante en pot
            qP({ { 300.f, 206.f }, { 326.f, 206.f }, { 322.f, 236.f }, { 304.f, 236.f } }, TERRACOTTA);
            qC(305.f, 192.f, 8.f, sf::Color(60, 150, 80), 0.6f, 1.8f);
            qC(313.f, 185.f, 8.f, sf::Color(80, 170, 90), 0.6f, 2.0f);
            qC(321.f, 192.f, 8.f, sf::Color(60, 150, 80), 0.6f, 1.8f);

            // ---------------- Douche ----------------
            qZel(335.f, 28.f, 128.f, 208.f, sf::Color(175, 212, 242),
                sf::Color(145, 192, 232), sf::Color(195, 226, 248));      // fond carrele    // fond carrele
            qR(330.f, 226.f, 140.f, 10.f, sf::Color(238, 238, 232));      // bac
            qC(392.f, 230.f, 50.f, sf::Color(150, 215, 235, 170), 1.f, 0.1f);   // flaque

            // Vapeur + eau + eclaboussures : seulement tant que la douche coule
            if (!sdbCorrigee)
            {
                // Un peu de vapeur
                for (int i = 0; i < 3; i++)
                    qC(355.f + i * 38.f, 120.f - std::fmod(t * 14.f + i * 30.f, 60.f), 12.f,
                        sf::Color(255, 255, 255, 35));

                // EAU QUI COULE : 18 filets qui tombent en s'ecartant du pommeau
                for (int i = 0; i < 18; i++)
                {
                    float vitesse = 1.3f + (i % 3) * 0.25f;
                    float s = std::fmod(t * vitesse + i * 0.173f, 1.f);
                    float x0 = 372.f + i * (40.f / 17.f);
                    float x = x0 + (x0 - 392.f) * 0.5f * s;
                    float y = 58.f + s * 166.f;
                    qR(x, y, 2.f, 11.f, sf::Color(160, 215, 245, 210));
                }
                // Eclaboussures au sol
                for (int k = 0; k < 6; k++)
                {
                    float h = std::fabs(std::sin(t * 7.f + k * 1.3f)) * 7.f;
                    qC(366.f + k * 12.f, 226.f - h, 2.f, sf::Color(200, 235, 250, 200));
                }
            }

            // Vitre + cadre chrome
            qR(337.f, 29.f, 126.f, 205.f, sf::Color(200, 240, 245, 45));
            qR(345.f, 40.f, 6.f, 150.f, sf::Color(255, 255, 255, 50));
            qR(332.f, 24.f, 5.f, 214.f, CHROME);
            qR(463.f, 24.f, 5.f, 214.f, CHROME);
            qR(332.f, 24.f, 136.f, 5.f, CHROME);

            // Tuyau, bras, pommeau (au premier plan) + mitigeur
            qR(450.f, 29.f, 6.f, 95.f, CHROME);
            qR(396.f, 36.f, 58.f, 5.f, CHROME);
            qR(388.f, 42.f, 8.f, 6.f, CHROME);
            qC(392.f, 52.f, 26.f, sf::Color(170, 176, 186), 1.f, 0.28f);
            qC(392.f, 49.f, 26.f, sf::Color(215, 220, 226), 1.f, 0.28f);
            qC(453.f, 130.f, 12.f, sf::Color(190, 195, 203));
            qC(453.f, 130.f, 7.f, sf::Color(225, 228, 233));
            qR(449.f, 128.f, 9.f, 3.f, sf::Color(120, 125, 135));

            // ---- EFFET "EAU ECONOMISEE" : seulement apres avoir eteint la douche ----
            if (sdbCorrigee)
            {
                // u = secondes ecoulees depuis le clic sur le mitigeur
                float u = t - sdbTempsArret;

                // 2 ondes vertes qui partent du pommeau et s'effacent
                for (int k = 0; k < 2; k++)
                {
                    float v = (u - k * 0.35f) / 1.2f;       // 0 -> 1 pendant 1,2 s
                    if (v > 0.f && v < 1.f)
                        qRing(392.f, 52.f, 20.f + v * 60.f, 3.f,
                            sf::Color(90, 210, 120, alpha(220.f * (1.f - v))), 1.f, 0.3f);
                }

                // Badge vert qui apparait en grandissant (0,4 s) puis flotte doucement
                float pop = std::min(1.f, u / 0.4f);
                float yb = 140.f + 3.f * std::sin(u * 3.f);
                qC(392.f, yb, 27.f * pop, sf::Color(255, 255, 255, 210));
                qC(392.f, yb, 23.f * pop, sf::Color(60, 190, 110));
                if (pop >= 1.f)
                {
                    // Coche : 2 traits (petit vers le bas, grand vers le haut)
                    qR(382.f, yb - 1.f, 10.f, 4.f, sf::Color::White, 45.f);
                    qR(388.f, yb + 7.f, 19.f, 4.f, sf::Color::White, -50.f);
                }

                // Etincelles qui tournent autour du badge et scintillent
                for (int i = 0; i < 6; i++)
                {
                    float ang = i * 1.047f + u * 1.5f;
                    float rr = 42.f + 6.f * std::sin(u * 4.f + i);
                    float tw = std::fabs(std::sin(u * 5.f + i));
                    qC(392.f + rr * std::cos(ang), yb + rr * std::sin(ang) * 0.8f,
                        2.f + 3.f * tw, sf::Color(255, 240, 160, alpha(120.f + 135.f * tw)),
                        1.f, 1.f, 4);
                }
            }

            qLabel("SALLE DE BAIN");
        };

    // ------------------------------------------------------------------------
    // SCENE 2 : CUISINE (robinet qui fuit)
    // ------------------------------------------------------------------------
    auto dessinerCuisine = [&](float t)
        {
            qR(0.f, 0.f, 500.f, 283.f, sf::Color(250, 238, 212));
            qR(0.f, 0.f, 500.f, 120.f, sf::Color(255, 240, 200, 35));

            // Placards hauts (emeraude, poignees dorees)
                        // Placards hauts (bleu, poignees dorees)
            for (int i = 0; i < 3; i++)
            {
                float x = 20.f + i * 74.f;
                qR(x, 38.f, 68.f, 64.f, sf::Color(40, 80, 160));
                qR(x + 6.f, 44.f, 56.f, 52.f, sf::Color(58, 105, 190));
                qR(x + 30.f, 92.f, 8.f, 3.f, OR);
            }

            // Fenetre en arc au-dessus de l'evier
            qR(285.f, 60.f, 80.f, 56.f, EMERAUDE);
            qC(325.f, 60.f, 40.f, EMERAUDE, 1.f, 1.f, 40);
            qR(291.f, 62.f, 68.f, 52.f, CIEL);
            qC(325.f, 62.f, 34.f, CIEL, 1.f, 1.f, 40);
            qR(323.f, 28.f, 3.f, 86.f, EMERAUDE);
            qR(291.f, 88.f, 68.f, 3.f, EMERAUDE);

            // Etagere avec 3 bocaux d'epices
            qR(395.f, 86.f, 95.f, 5.f, sf::Color(160, 110, 70));
            const sf::Color epices[3] = { sf::Color(200, 120, 50), sf::Color(120, 160, 80), sf::Color(200, 60, 50) };
            for (int i = 0; i < 3; i++)
            {
                qR(402.f + i * 30.f, 62.f, 16.f, 24.f, sf::Color(235, 225, 205));
                qR(404.f + i * 30.f, 70.f, 12.f, 14.f, epices[i]);
                qR(402.f + i * 30.f, 58.f, 16.f, 4.f, OR);
            }

            // Dosseret zellige
            qZel(0.f, 118.f, 500.f, 60.f, sf::Color(245, 236, 214),
                sf::Color(50, 120, 200), sf::Color(245, 238, 218));
            qR(0.f, 114.f, 500.f, 5.f, OR);
            qR(280.f, 114.f, 90.f, 5.f, sf::Color(240, 225, 195));

            // Plan de travail + meubles bas
            qR(0.f, 176.f, 500.f, 12.f, sf::Color(214, 176, 128));
            qR(0.f, 186.f, 500.f, 4.f, sf::Color(180, 140, 95));
            qR(0.f, 190.f, 500.f, 62.f, sf::Color(244, 236, 218));
            for (int i = 0; i < 8; i++)
            {
                float x = 8.f + i * 62.f;
                qR(x, 196.f, 56.f, 50.f, sf::Color(42, 85, 165));
                qR(x + 5.f, 201.f, 46.f, 40.f, sf::Color(60, 108, 192));
                qR(x + 22.f, 200.f, 12.f, 3.f, OR);
            }
            qR(0.f, 250.f, 500.f, 8.f, sf::Color(110, 75, 55));
            qZel(0.f, 258.f, 500.f, 25.f, sf::Color(228, 205, 165),
                sf::Color(205, 175, 130), sf::Color(240, 225, 190));

            // Objets decoratifs : tajine, saladier, theiere, plante aromatique
            qR(100.f, 166.f, 40.f, 10.f, TERRACOTTA);
            qP({ { 104.f, 166.f }, { 136.f, 166.f }, { 120.f, 126.f } }, sf::Color(200, 100, 60));
            qR(108.f, 158.f, 24.f, 5.f, TURQUOISE);
            qC(120.f, 124.f, 4.f, OR);

            qC(215.f, 170.f, 18.f, sf::Color(40, 150, 130), 1.f, 0.55f);
            qC(208.f, 160.f, 6.f, sf::Color(240, 140, 30));
            qC(220.f, 158.f, 6.f, sf::Color(240, 140, 30));
            qC(214.f, 153.f, 5.f, sf::Color(245, 220, 70));

            qR(398.f, 172.f, 50.f, 4.f, OR);
            qRing(402.f, 160.f, 9.f, 3.f, sf::Color(170, 175, 185));
            qC(420.f, 162.f, 16.f, sf::Color(205, 210, 218), 1.f, 0.9f);
            qC(420.f, 146.f, 8.f, sf::Color(215, 220, 226), 1.f, 0.6f);
            qC(420.f, 140.f, 3.f, OR);
            qP({ { 434.f, 158.f }, { 448.f, 142.f }, { 451.f, 146.f }, { 438.f, 164.f } },
                sf::Color(190, 195, 205));

            qP({ { 462.f, 150.f }, { 482.f, 150.f }, { 478.f, 174.f }, { 466.f, 174.f } }, TERRACOTTA);
            qC(466.f, 142.f, 7.f, sf::Color(70, 160, 80), 0.7f, 1.4f);
            qC(472.f, 138.f, 7.f, sf::Color(90, 180, 95), 0.7f, 1.4f);
            qC(478.f, 143.f, 7.f, sf::Color(70, 160, 80), 0.7f, 1.4f);

            // Evier inox + robinet
            qR(272.f, 176.f, 106.f, 14.f, sf::Color(150, 160, 172));
            qR(274.f, 184.f, 102.f, 5.f, EAU);
            qR(266.f, 172.f, 118.f, 5.f, CHROME);
            qR(321.f, 148.f, 9.f, 26.f, CHROME);
            qR(300.f, 142.f, 31.f, 7.f, CHROME);
            qR(298.f, 142.f, 8.f, 16.f, CHROME);
            qR(299.f, 156.f, 6.f, 4.f, sf::Color(165, 170, 180));
            qR(318.f, 140.f, 16.f, 4.f, sf::Color(150, 155, 165), -15.f);

            // FUITE : 2 gouttes qui se forment, tombent, puis ondulation dans l'evier
            // (seulement tant que le robinet n'est pas repare)
            if (!cuisineCorrigee)
            {
                for (int k = 0; k < 2; k++)
                {
                    float u = std::fmod(t * 0.9f + k * 0.5f, 1.f);
                    float taille = 1.2f + 1.8f * std::min(1.f, u * 4.f);
                    qC(302.f, 160.f + 24.f * u * u, taille, sf::Color(110, 190, 235), 0.8f, 1.4f);
                    if (u < 0.45f)
                        qRing(302.f, 186.f, 3.f + u * 30.f, 1.5f,
                            sf::Color(220, 240, 252, alpha(220.f * (1.f - u / 0.45f))), 1.f, 0.25f);
                }
            }

            // ---- EFFET "EAU ECONOMISEE" : apres la reparation du robinet ----
            // ondes depuis le bec du robinet (302,160), badge au-dessus de l'evier
            if (cuisineCorrigee)
                qSucces(t - cuisineTempsArret, 302.f, 160.f, 325.f, 100.f);

            qLabel("CUISINE");
        };


    // SCENE 3 : JARDIN (tuyau qui arrose une terre nue)

    auto dessinerJardin = [&](float t)
        {
            // Ciel + mur du patio a creneaux (comme le Ferran) + niches en arc
            qR(0.f, 0.f, 500.f, 50.f, sf::Color(172, 220, 242));
            qR(0.f, 44.f, 500.f, 90.f, sf::Color(246, 234, 208));
            for (int i = 0; i < 11; i++)
                qR(i * 48.f + 6.f, 34.f, 28.f, 12.f, sf::Color(246, 234, 208));

            const float niches[3] = { 110.f, 230.f, 350.f };
            for (int i = 0; i < 3; i++)
            {
                float x = niches[i];
                qR(x, 66.f, 60.f, 64.f, EMERAUDE);
                qC(x + 30.f, 66.f, 30.f, EMERAUDE, 1.f, 1.f, 40);
                qR(x + 6.f, 68.f, 48.f, 62.f, sf::Color(238, 226, 196));
                qC(x + 30.f, 68.f, 24.f, sf::Color(238, 226, 196), 1.f, 1.f, 40);
                qR(x + 22.f, 112.f, 16.f, 18.f, TERRACOTTA);
                qC(x + 30.f, 104.f, 9.f, sf::Color(70, 160, 80), 0.8f, 1.5f);
                qC(x + 22.f, 108.f, 6.f, sf::Color(90, 180, 95), 0.8f, 1.3f);
                qC(x + 38.f, 108.f, 6.f, sf::Color(90, 180, 95), 0.8f, 1.3f);
            }

            // Bougainvillier sur le mur (a droite)
            for (int i = 0; i < 12; i++)
            {
                float x = 440.f + (i * 23) % 60;
                float y = 52.f + (i * 31) % 60;
                qC(x, y, 6.f + (i % 3) * 2.f, sf::Color(70, 150, 75));
                qC(x + 3.f, y - 2.f, 4.f + (i % 2) * 2.f, sf::Color(205, 65, 135));
            }

            // Pelouse + bande zellige au pied du mur
            qR(0.f, 134.f, 500.f, 149.f, sf::Color(126, 190, 100));
            for (int i = 0; i < 6; i++)
                qR(0.f, 150.f + i * 22.f, 500.f, 11.f, sf::Color(136, 200, 108));
            qZel(0.f, 130.f, 500.f, 16.f, sf::Color(70, 140, 215),
                sf::Color(245, 238, 220), EMERAUDE);

            // Citronnier
            qR(24.f, 96.f, 10.f, 96.f, sf::Color(120, 85, 60));
            qC(30.f, 78.f, 34.f, sf::Color(70, 160, 75));
            qC(10.f, 92.f, 22.f, sf::Color(80, 170, 85));
            qC(52.f, 92.f, 22.f, sf::Color(60, 150, 70));
            qC(18.f, 80.f, 4.f, sf::Color(250, 220, 70));
            qC(42.f, 88.f, 4.f, sf::Color(250, 220, 70));
            qC(30.f, 100.f, 4.f, sf::Color(250, 220, 70));

            // Massif de fleurs (a gauche) : les plantes sont bien ici
            qR(16.f, 192.f, 168.f, 60.f, sf::Color(210, 190, 160));
            qR(20.f, 196.f, 160.f, 52.f, sf::Color(104, 70, 48));
            const sf::Color fleurs[6] = {
                sf::Color(230, 90, 140), sf::Color(250, 200, 60), sf::Color(210, 60, 60),
                sf::Color(150, 90, 190), sf::Color(240, 140, 40), sf::Color(250, 245, 240) };
            for (int i = 0; i < 6; i++)
            {
                float px = 38.f + i * 25.f;
                float h = 22.f + (i % 3) * 8.f;
                qR(px, 236.f - h, 3.f, h, sf::Color(50, 130, 60));
                qC(px - 5.f, 236.f - h * 0.5f, 6.f, sf::Color(70, 165, 80), 1.f, 0.5f);
                qC(px + 8.f, 236.f - h * 0.35f, 6.f, sf::Color(70, 165, 80), 1.f, 0.5f);
                qC(px + 1.5f, 236.f - h - 2.f, 6.f, fleurs[i]);
                qC(px + 1.5f, 236.f - h - 2.f, 2.5f, sf::Color(250, 220, 80));
            }

            // Petite lanterne decorative
            qC(199.f, 206.f, 8.f, OR, 1.f, 0.8f, 6);
            qR(193.f, 206.f, 12.f, 18.f, sf::Color(235, 190, 70));
            qR(195.f, 210.f, 8.f, 10.f, sf::Color(255, 235, 160));

            // ---- Jet d'eau : ou retombe-t-il ? (depend de la position du bec) ----
            // jv = vitesse de depart du jet ; imp = point d'impact (fin de la chute).
            // Au depart : imp = environ (292, 226), la terre nue, comme avant.
            const sf::Vector2f jv = jardinVitesse();
            const sf::Vector2f imp = jardinBec + jv + sf::Vector2f(0.f, 62.f);
            const bool surTerre = jardinTerre.contains(imp);
            const bool surFleurs = jardinFleurs.contains(imp);

            // TERRE NUE (au centre) : c'est elle qui est arrosee pour rien
            qR(216.f, 186.f, 138.f, 72.f, sf::Color(210, 190, 160));
            qR(220.f, 190.f, 130.f, 64.f, sf::Color(92, 60, 40));
            qR(232.f, 200.f, 18.f, 2.f, sf::Color(70, 45, 30), 15.f);
            qR(318.f, 205.f, 20.f, 2.f, sf::Color(70, 45, 30), -20.f);
            qR(250.f, 244.f, 22.f, 2.f, sf::Color(70, 45, 30), 8.f);
            float onde = 1.f + 0.03f * std::sin(t * 3.f);
            // la flaque n'existe que si le jet retombe sur la terre
            if (surTerre)
                qC(imp.x - 2.f, imp.y + 3.f, 50.f, sf::Color(115, 185, 225, 170), onde, 0.3f);

            // Palmier en pot (a droite)
            for (int i = 0; i < 5; i++)
                qR(470.f, 200.f, 6.f, 46.f, sf::Color(55 + i * 8, 150 + i * 6, 75), 180.f + (-50.f + i * 25.f));
            qP({ { 452.f, 200.f }, { 488.f, 200.f }, { 484.f, 246.f }, { 456.f, 246.f } }, TERRACOTTA);
            qR(453.f, 212.f, 34.f, 5.f, TURQUOISE);

            // Tuyau enroule + tuyau vers un piquet + lance en laiton
            qRing(412.f, 244.f, 22.f, 4.f, sf::Color(235, 140, 45), 1.f, 0.45f);
            qRing(412.f, 244.f, 15.f, 4.f, sf::Color(235, 140, 45), 1.f, 0.45f);
            qRing(412.f, 244.f, 8.f, 4.f, sf::Color(235, 140, 45), 1.f, 0.45f);
            qR(366.f, 238.f, 30.f, 5.f, sf::Color(235, 140, 45));
            qR(372.f, 150.f, 4.f, 92.f, sf::Color(110, 80, 55));            // piquet
            qR(364.f, 142.f, 5.f, 100.f, sf::Color(235, 140, 45));           // tuyau
            qR(365.f, 142.f, 1.5f, 96.f, sf::Color(255, 200, 120, 150));

            // Bout du tuyau + bec en laiton : ils suivent jardinBec (que le joueur deplace).
            // Au depart ils recouvrent exactement l'ancien bec fixe.
            {
                const sf::Vector2f dir = jardinDir();
                sf::Vector2f dd = jardinBec - jardinBase;
                float dist = std::sqrt(dd.x * dd.x + dd.y * dd.y);
                // le tuyau s'affaisse un peu quand il est tendu loin (rien au depart)
                float affaissement = std::min(34.f, std::max(0.f, dist - 24.f) * 0.25f);
                sf::Vector2f milieu = (jardinBase + jardinBec) / 2.f;
                sf::Vector2f ctl(milieu.x, milieu.y + affaissement);

                // tuyau orange = courbe dessinee avec 29 petits ronds
                for (int i = 0; i <= 28; i++)
                {
                    float s = i / 28.f;
                    float ca = (1.f - s) * (1.f - s);
                    float cb = 2.f * (1.f - s) * s;
                    float cc = s * s;
                    qC(ca * jardinBase.x + cb * ctl.x + cc * jardinBec.x,
                        ca * jardinBase.y + cb * ctl.y + cc * jardinBec.y,
                        2.6f, sf::Color(235, 140, 45));
                }

                // bec en laiton : 18 de long, large (8) cote tuyau, fin (5) cote sortie
                const sf::Vector2f nb = jardinBec - dir * 18.f;
                const sf::Vector2f nrm(-dir.y, dir.x);
                qP({ nb + nrm * 4.f, nb - nrm * 4.f, jardinBec - nrm * 2.5f, jardinBec + nrm * 2.5f },
                    sf::Color(200, 170, 60));
            }

            // EAU : 24 gouttes en arc qui partent du bec et retombent la ou le jet arrive
            for (int i = 0; i < 24; i++)
            {
                float s = std::fmod(t * 0.8f + i / 24.f, 1.f);
                float x = jardinBec.x + jv.x * s;
                float y = jardinBec.y + jv.y * s + 62.f * s * s;
                qC(x, y, 2.4f, sf::Color(150, 210, 245, 230), 1.f, 1.3f);
            }
            // ondulations la ou l'eau retombe (terre ou fleurs)
            if (surTerre || surFleurs)
            {
                for (int k = 0; k < 2; k++)
                {
                    float u = std::fmod(t * 1.3f + k * 0.5f, 1.f);
                    qRing(imp.x, imp.y + 3.f, 6.f + u * 26.f, 2.f,
                        sf::Color(225, 245, 255, alpha(200.f * (1.f - u))), 1.f, 0.3f);
                }
            }
            // gouttelettes qui rebondissent sur les fleurs : elles sont arrosees !
            if (surFleurs)
            {
                for (int k = 0; k < 6; k++)
                {
                    float h = std::fabs(std::sin(t * 7.f + k * 1.3f)) * 9.f;
                    qC(imp.x - 15.f + k * 6.f, imp.y - h, 2.2f, sf::Color(200, 235, 250, 220));
                }
            }

            // Chemin zellige au premier plan
            qZel(0.f, 255.f, 500.f, 28.f, sf::Color(232, 214, 182),
                sf::Color(210, 190, 155), TURQUOISE);

            // ---- EFFET "EAU ECONOMISEE" : fleurs arrosees ----
            // ondes depuis l'endroit ou l'eau arrive, badge au-dessus du massif
            if (jardinCorrigee)
                qSucces(t - jardinTempsArret, imp.x, imp.y + 3.f, 120.f, 158.f);

            qLabel("JARDIN");
        };


    // SCENE 4 : GARAGE (voiture lavee au tuyau, seau a cote)

    auto dessinerGarage = [&](float t)
        {
            // Mur + bande zellige + sol en beton
            qR(0.f, 0.f, 500.f, 283.f, sf::Color(240, 232, 215));
            qR(0.f, 0.f, 500.f, 120.f, sf::Color(255, 240, 200, 35));
            qZel(0.f, 160.f, 500.f, 16.f, sf::Color(70, 140, 215),
                sf::Color(245, 238, 220), EMERAUDE);
            qR(0.f, 176.f, 500.f, 107.f, sf::Color(192, 194, 190));
            for (int i = 0; i < 10; i++)
                qR(i * 50.f, 176.f, 2.f, 107.f, sf::Color(180, 182, 178));
            qR(0.f, 230.f, 500.f, 2.f, sf::Color(180, 182, 178));

            // Porte de garage a panneaux + petites vitres + cadre emeraude
            qR(24.f, 38.f, 300.f, 122.f, sf::Color(226, 222, 210));
            for (int i = 0; i < 6; i++)
                qR(24.f, 38.f + i * 20.f, 300.f, 2.f, sf::Color(190, 185, 172));
            for (int i = 0; i < 4; i++)
                qR(40.f + i * 68.f, 48.f, 50.f, 14.f, sf::Color(170, 215, 230));
            qR(18.f, 30.f, 312.f, 10.f, EMERAUDE);
            qR(18.f, 30.f, 8.f, 134.f, EMERAUDE);
            qR(322.f, 30.f, 8.f, 134.f, EMERAUDE);

            // Fenetre en arc
            qR(385.f, 70.f, 56.f, 50.f, EMERAUDE);
            qC(413.f, 70.f, 28.f, EMERAUDE, 1.f, 1.f, 40);
            qR(389.f, 72.f, 48.f, 46.f, CIEL);
            qC(413.f, 72.f, 24.f, CIEL, 1.f, 1.f, 40);
            qR(412.f, 48.f, 3.f, 70.f, EMERAUDE);

            // Robinet mural
            qR(446.f, 112.f, 18.f, 10.f, CHROME);
            qR(456.f, 104.f, 3.f, 9.f, sf::Color(120, 125, 135));
            qC(457.f, 104.f, 5.f, sf::Color(210, 60, 50));

            // Flaques sous la voiture
            qC(230.f, 250.f, 125.f, sf::Color(130, 195, 228, 160), 1.f, 0.09f);

            // ---------------- Voiture (turquoise, vue de profil) ----------------
            qC(228.f, 246.f, 140.f, sf::Color(0, 0, 0, 55), 1.f, 0.1f);
            qC(120.f, 198.f, 20.f, sf::Color(35, 155, 160));
            qC(338.f, 198.f, 20.f, sf::Color(35, 155, 160));
            qR(120.f, 178.f, 218.f, 40.f, sf::Color(35, 155, 160));
            qP({ { 168.f, 180.f }, { 196.f, 142.f }, { 290.f, 142.f }, { 322.f, 180.f } },
                sf::Color(30, 140, 146));
            qP({ { 177.f, 176.f }, { 199.f, 148.f }, { 236.f, 148.f }, { 236.f, 176.f } },
                sf::Color(184, 226, 238));
            qP({ { 244.f, 148.f }, { 286.f, 148.f }, { 312.f, 176.f }, { 244.f, 176.f } },
                sf::Color(184, 226, 238));
            qR(108.f, 206.f, 244.f, 6.f, sf::Color(24, 110, 115));
            qR(236.f, 180.f, 2.f, 28.f, sf::Color(24, 110, 115));
            qR(222.f, 188.f, 12.f, 3.f, CHROME);
            qR(246.f, 188.f, 12.f, 3.f, CHROME);
            qC(348.f, 192.f, 6.f, sf::Color(255, 238, 160));
            qR(100.f, 190.f, 6.f, 12.f, sf::Color(210, 50, 50));
            qR(344.f, 208.f, 16.f, 8.f, CHROME);

            // Roues
            const float roues[2] = { 158.f, 302.f };
            for (int i = 0; i < 2; i++)
            {
                qC(roues[i], 216.f, 26.f, sf::Color(22, 55, 60));
                qC(roues[i], 220.f, 22.f, sf::Color(30, 30, 36));
                qC(roues[i], 220.f, 12.f, sf::Color(190, 195, 202));
                qC(roues[i], 220.f, 4.f, sf::Color(90, 95, 100));
            }

            // Mousse de savon sur le toit, le capot et les portieres
            const float mousse[][3] = {
                { 210.f, 142.f, 8.f }, { 235.f, 138.f, 9.f }, { 262.f, 140.f, 8.f },
                { 285.f, 144.f, 7.f }, { 330.f, 176.f, 8.f }, { 150.f, 177.f, 7.f },
                { 220.f, 160.f, 6.f }, { 270.f, 162.f, 6.f }, { 190.f, 186.f, 5.f },
                { 300.f, 190.f, 5.f }, { 250.f, 200.f, 4.f } };
            for (const auto& m : mousse)
                qC(m[0], m[1], m[2], sf::Color(255, 255, 255, 235));

            // Seau a gauche (l'alternative !) : anse, corps bleu, eau savonneuse, eponge
            qRing(60.f, 228.f, 23.f, 3.f, sf::Color(150, 155, 162), 1.f, 0.95f);
            qP({ { 34.f, 230.f }, { 86.f, 230.f }, { 80.f, 272.f }, { 40.f, 272.f } },
                sf::Color(60, 130, 190));
            qP({ { 36.f, 240.f }, { 84.f, 240.f }, { 83.f, 246.f }, { 37.f, 246.f } },
                sf::Color(90, 160, 215));
            qC(60.f, 230.f, 26.f, sf::Color(45, 105, 160), 1.f, 0.2f);
            qC(60.f, 231.f, 23.f, EAU, 1.f, 0.15f);
            qC(52.f, 228.f, 4.f, sf::Color::White);
            qC(63.f, 227.f, 5.f, sf::Color::White);
            qC(70.f, 229.f, 3.f, sf::Color::White);
            // eponge posee a cote du seau (elle disparait quand elle sert a frotter la voiture)
            if (!garageCorrigee)
            {
                qR(92.f, 262.f, 18.f, 10.f, sf::Color(250, 215, 70));
                qC(98.f, 266.f, 1.5f, sf::Color(225, 185, 40));
                qC(104.f, 268.f, 1.5f, sf::Color(225, 185, 40));
            }

            // Tuyau : robinet -> sol -> piquet -> lance
            qR(455.f, 122.f, 5.f, 138.f, sf::Color(235, 140, 45));
            qR(394.f, 255.f, 66.f, 5.f, sf::Color(235, 140, 45));
            qR(397.f, 130.f, 4.f, 132.f, sf::Color(120, 125, 130));        // piquet
            qR(392.f, 134.f, 5.f, 126.f, sf::Color(235, 140, 45));
            qP({ { 394.f, 131.f }, { 394.f, 139.f }, { 376.f, 140.f }, { 376.f, 135.f } },
                sf::Color(200, 170, 60));

            // Eau + ruissellement : seulement tant que le tuyau coule
            if (!garageTuyauArrete)
            {
                // EAU : 22 gouttes en arc vers le toit
                for (int i = 0; i < 22; i++)
                {
                    float s = std::fmod(t * 0.9f + i / 22.f, 1.f);
                    float x = 376.f - 126.f * s;
                    float y = 136.f - 16.f * std::sin(3.14159f * s) + 8.f * s;
                    qC(x, y, 2.4f, sf::Color(150, 210, 245, 230), 1.f, 1.2f);
                }
                // Ruissellement le long de la voiture
                for (int i = 0; i < 8; i++)
                {
                    float y = 216.f + std::fmod(t * 70.f + i * 23.f, 32.f);
                    qC(130.f + i * 30.f, y, 2.f, sf::Color(150, 210, 240, 200), 1.f, 1.4f);
                }
            }

            // ---- ETAPE 1 : le tuyau vient d'etre arrete -> petite onde bleue au bout de la lance ----
            if (garageTuyauArrete)
            {
                float v0 = (t - garageTempsTuyau) / 0.7f;      // 0 -> 1 pendant 0,7 s
                if (v0 > 0.f && v0 < 1.f)
                    qRing(376.f, 137.f, 6.f + v0 * 26.f, 2.f,
                        sf::Color(150, 210, 245, alpha(220.f * (1.f - v0))), 1.f, 0.6f);
            }

            // ---- ETAPE 2 : le seau est utilise -> l'eponge frotte la voiture + effet de reussite ----
            if (garageCorrigee)
            {
                float u = t - garageTempsSeau;

                // l'eponge (celle du seau) va et vient sur la portiere
                float ex = 205.f + 32.f * std::sin(u * 4.f);
                float ey = 186.f + 3.f * std::sin(u * 8.f);
                qR(ex - 9.f, ey - 5.f, 18.f, 10.f, sf::Color(250, 215, 70));
                qC(ex - 3.f, ey, 1.5f, sf::Color(225, 185, 40));
                qC(ex + 3.f, ey + 2.f, 1.5f, sf::Color(225, 185, 40));
                // bulles de savon autour de l'eponge
                for (int k = 0; k < 3; k++)
                    qC(ex - 12.f + k * 12.f, ey - 9.f - 3.f * std::sin(u * 6.f + k),
                        3.f + k, sf::Color(255, 255, 255, 210));

                // bulles qui montent du seau
                for (int k = 0; k < 4; k++)
                {
                    float p = std::fmod(u * 0.8f + k * 0.25f, 1.f);
                    qC(50.f + k * 8.f, 224.f - p * 34.f, 2.f + (k % 2),
                        sf::Color(255, 255, 255, alpha(200.f * (1.f - p))));
                }

                // meme effet de reussite que la salle de bain (ondes depuis le seau)
                qSucces(u, 60.f, 236.f, 175.f, 100.f);
            }

            qLabel("GARAGE");
        };

    // HUD DE QATRA 

    sf::RectangleShape qBandeau({ 1000.f, 84.f });                 // fond discret derriere le HUD
    qBandeau.setFillColor(sf::Color(14, 30, 70));
    sf::RectangleShape qBandeauLisere({ 1000.f, 2.f });
    qBandeauLisere.setPosition({ 0.f, 82.f });
    qBandeauLisere.setFillColor(sf::Color(240, 200, 90, 160));

    sf::RectangleShape qHudOmbre({ 760.f, 72.f });
    qHudOmbre.setPosition({ 124.f, 10.f });
    qHudOmbre.setFillColor(sf::Color(0, 0, 0, 70));

    sf::RectangleShape qHudFond({ 760.f, 72.f });
    qHudFond.setPosition({ 120.f, 6.f });
    qHudFond.setFillColor(sf::Color(20, 45, 100, 235));
    qHudFond.setOutlineThickness(3.f);
    qHudFond.setOutlineColor(sf::Color(240, 200, 90));

    sf::RectangleShape qHudBarre({ 10.f, 72.f });
    qHudBarre.setPosition({ 120.f, 6.f });
    qHudBarre.setFillColor(sf::Color(60, 130, 220));

    sf::Text qHudTitre(font, L"Mission Goutte \u2014 CHAQUE GOUTTE COMPTE", 20);
    qHudTitre.setStyle(sf::Text::Bold);
    qHudTitre.setFillColor(sf::Color(255, 215, 90));
    qHudTitre.setPosition({ 142.f, 8.f });

    sf::Text qHudObjectif(font, L"OBJECTIF : \u00C9CONOMISER L'EAU", 15);
    qHudObjectif.setFillColor(sf::Color(240, 215, 130));
    qHudObjectif.setPosition({ 142.f, 37.f });

    sf::Text qHudScore(font, "", 16);                               // aligne a droite (voir boucle)
    qHudScore.setStyle(sf::Text::Bold);
    qHudScore.setFillColor(sf::Color::White);

    sf::Text qHudPourcent(font, "", 15);                            // aligne a droite
    qHudPourcent.setFillColor(sf::Color(240, 215, 130));

    sf::RectangleShape qHudProgressFond({ 716.f, 8.f });
    qHudProgressFond.setPosition({ 142.f, 62.f });
    qHudProgressFond.setFillColor(sf::Color(0, 0, 0, 90));

    sf::RectangleShape qHudProgress({ 0.f, 8.f });
    qHudProgress.setPosition({ 142.f, 62.f });
    qHudProgress.setFillColor(sf::Color(70, 165, 240));

    // ------------------------------------------------------------------------
    // QATRA : PANNEAU DE VICTOIRE BLEU (meme structure que celui de NQIYA)
    // Les boutons STAGE SUIVANT / MENU PRINCIPAL sont ceux de NQIYA (memes
    // rectangles, memes textes, memes positions).
    // ------------------------------------------------------------------------
    sf::RectangleShape qVictoireOmbre({ 640.f, 250.f });
    qVictoireOmbre.setPosition({ 184.f, 234.f });
    qVictoireOmbre.setFillColor(sf::Color(0, 0, 0, 80));

    sf::RectangleShape qVictoireFond({ 640.f, 250.f });
    qVictoireFond.setPosition({ 180.f, 230.f });
    qVictoireFond.setFillColor(sf::Color(14, 38, 96, 242));
    qVictoireFond.setOutlineThickness(3.f);
    qVictoireFond.setOutlineColor(sf::Color(240, 200, 90));

    sf::RectangleShape qVictoireBarre({ 10.f, 250.f });
    qVictoireBarre.setPosition({ 180.f, 230.f });
    qVictoireBarre.setFillColor(sf::Color(60, 130, 220));

    sf::Text qVictoireTitre(font, "BRAVO ! EAU ECONOMISEE !", 34);
    qVictoireTitre.setStyle(sf::Text::Bold);
    qVictoireTitre.setFillColor(sf::Color(255, 215, 90));
    qVictoireTitre.setOutlineThickness(2.f);
    qVictoireTitre.setOutlineColor(sf::Color(30, 70, 150));
    centrerTexte(qVictoireTitre, { 505.f, 280.f });

    sf::Text qVictoireResultat(font, "", 22);                       // rempli a la victoire
    qVictoireResultat.setFillColor(sf::Color::White);

    sf::Text qVictoireTemps(font, "", 20);                          // rempli a la victoire
    qVictoireTemps.setFillColor(sf::Color(240, 215, 130));

    // Separateurs entre les 4 scenes
    sf::RectangleShape qSepV({ 4.f, 566.f });
    qSepV.setPosition({ 498.f, 84.f });
    qSepV.setFillColor(sf::Color(20, 45, 100));
    sf::RectangleShape qSepVor({ 1.5f, 566.f });
    qSepVor.setPosition({ 499.25f, 84.f });
    qSepVor.setFillColor(sf::Color(240, 200, 90, 200));
    sf::RectangleShape qSepH({ 1000.f, 4.f });
    qSepH.setPosition({ 0.f, 365.f });
    qSepH.setFillColor(sf::Color(20, 45, 100));
    sf::RectangleShape qSepHor({ 1000.f, 1.5f });
    qSepHor.setPosition({ 0.f, 366.25f });
    qSepHor.setFillColor(sf::Color(240, 200, 90, 200));


    // QATRA - vues + hitboxes pour detecter les clics (une vue par scene)


    // SCENE 1 (salle de bain) : quart haut-gauche
    sf::View vueClicSdb(sf::FloatRect({ 0.f, 0.f }, { 500.f, 283.f }));
    vueClicSdb.setViewport(sf::FloatRect({ 0.f, 84.f / 650.f }, { 0.5f, 283.f / 650.f }));

    // Zone cliquable (invisible) autour du MITIGEUR de la douche.

    const sf::FloatRect sdbHitbox({ 431.f, 108.f }, { 44.f, 44.f });

    // SCENE 2 (cuisine) : quart haut-droite
    sf::View vueClicCuisine(sf::FloatRect({ 0.f, 0.f }, { 500.f, 283.f }));
    vueClicCuisine.setViewport(sf::FloatRect({ 0.5f, 84.f / 650.f }, { 0.5f, 283.f / 650.f }));

    // Zone autour du ROBINET qui fuit : corps (321,148), bec (298..331, 142..158),

    const sf::FloatRect cuisineHitbox({ 292.f, 134.f }, { 48.f, 46.f });

    // SCENE 3 (jardin) : quart bas-gauche.
    // Pas de hitbox fixe : la zone de saisie suit le bec du tuyau (voir les clics).
    sf::View vueClicJardin(sf::FloatRect({ 0.f, 0.f }, { 500.f, 283.f }));
    vueClicJardin.setViewport(sf::FloatRect({ 0.f, 367.f / 650.f }, { 0.5f, 283.f / 650.f }));

    // SCENE 4 (garage) : quart bas-droite
    sf::View vueClicGarage(sf::FloatRect({ 0.f, 0.f }, { 500.f, 283.f }));
    vueClicGarage.setViewport(sf::FloatRect({ 0.5f, 367.f / 650.f }, { 0.5f, 283.f / 650.f }));

    // Etape 1 : arreter le tuyau = cliquer sur le robinet mural, le tuyau le long du mur,
    // ou la lance (et le tuyau jusqu'au piquet).
    const sf::FloatRect garageHitboxTuyau[3] = {
        sf::FloatRect({ 440.f, 96.f }, { 32.f, 32.f }),      // robinet mural rouge
        sf::FloatRect({ 448.f, 128.f }, { 20.f, 132.f }),    // tuyau le long du mur
        sf::FloatRect({ 374.f, 126.f }, { 34.f, 134.f })     // lance + tuyau du piquet
    };
    // Etape 2 : le SEAU (anse (60,228) r23 + corps (34..86, 230..272))
    const sf::FloatRect garageHitboxSeau({ 26.f, 200.f }, { 68.f, 76.f });



    const float PI = 3.14159265f;

    // Couleur du ciel a une hauteur y (pour mimer le fond avec des formes "decoupees")
    auto skyAt = [](float y)
        {
            float k = std::clamp(y / 400.f, 0.f, 1.f);
            return sf::Color(
                static_cast<std::uint8_t>(88.f + (196.f - 88.f) * k),
                static_cast<std::uint8_t>(165.f + (228.f - 165.f) * k),
                static_cast<std::uint8_t>(225.f + (242.f - 225.f) * k));
        };

    // Rectangle en degrade (vertical ou horizontal) entre deux couleurs
    auto degradeRect = [](float x, float y, float w, float h,
        sf::Color c0, sf::Color c1, bool vertical)
        {
            sf::VertexArray v(sf::PrimitiveType::TriangleStrip, 4);
            if (vertical)
            {
                v[0].position = { x, y };         v[0].color = c0;
                v[1].position = { x + w, y };     v[1].color = c0;
                v[2].position = { x, y + h };     v[2].color = c1;
                v[3].position = { x + w, y + h }; v[3].color = c1;
            }
            else
            {
                v[0].position = { x, y };         v[0].color = c0;
                v[1].position = { x, y + h };     v[1].color = c0;
                v[2].position = { x + w, y };     v[2].color = c1;
                v[3].position = { x + w, y + h }; v[3].color = c1;
            }
            return v;
        };

    // ---------------- MENUS : STYLE ARCADE / JEUNESSE ----------------

    // Confettis geometriques neon qui flottent (carres, triangles, anneaux, plus)
    auto dessinerConfettis = [&](float t)
        {
            const sf::Color pal[5] = {
                sf::Color(0, 229, 255), sf::Color(255, 64, 160), sf::Color(255, 214, 10),
                sf::Color(120, 255, 110), sf::Color(170, 110, 255) };
            for (int i = 0; i < 22; i++)
            {
                float vx = 6.f + (i % 4) * 3.f;
                float x = std::fmod(i * 173.f + t * vx + 1000.f, 1060.f) - 30.f;
                float y = 40.f + std::fmod(i * 97.f, 520.f) + 14.f * std::sin(t * 0.9f + i);
                float rot = t * (20.f + i * 4.f) * ((i % 2) ? 1.f : -1.f);
                float sz = 6.f + (i % 4) * 2.f;
                sf::Color c = pal[i % 5];
                c.a = 140;

                if (i % 4 == 0)            // carre vide
                {
                    sf::RectangleShape s({ sz * 1.6f, sz * 1.6f });
                    s.setOrigin({ sz * 0.8f, sz * 0.8f });
                    s.setPosition({ x, y });
                    s.setRotation(sf::degrees(rot));
                    s.setFillColor(sf::Color::Transparent);
                    s.setOutlineThickness(2.f);
                    s.setOutlineColor(c);
                    window.draw(s);
                }
                else if (i % 4 == 1)       // triangle plein
                {
                    sf::CircleShape s(sz, 3);
                    s.setOrigin({ sz, sz });
                    s.setPosition({ x, y });
                    s.setRotation(sf::degrees(rot));
                    s.setFillColor(c);
                    window.draw(s);
                }
                else if (i % 4 == 2)       // anneau
                {
                    sf::CircleShape s(sz * 0.7f, 20);
                    s.setOrigin({ sz * 0.7f, sz * 0.7f });
                    s.setPosition({ x, y });
                    s.setFillColor(sf::Color::Transparent);
                    s.setOutlineThickness(2.f);
                    s.setOutlineColor(c);
                    window.draw(s);
                }
                else                       // signe plus
                {
                    for (int k = 0; k < 2; k++)
                    {
                        sf::RectangleShape s({ sz * 1.8f, 3.f });
                        s.setOrigin({ sz * 0.9f, 1.5f });
                        s.setPosition({ x, y });
                        s.setRotation(sf::degrees(rot + 90.f * k));
                        s.setFillColor(c);
                        window.draw(s);
                    }
                }
            }
        };

    // Cadre neon qui pulse autour de la fenetre + 4 coins "HUD" jaunes
    auto dessinerCadreNeon = [&](float t)
        {
            float p = 0.5f + 0.5f * std::sin(t * 2.f);

            sf::RectangleShape r1({ 976.f, 626.f });
            r1.setPosition({ 12.f, 12.f });
            r1.setFillColor(sf::Color::Transparent);
            r1.setOutlineThickness(3.f);
            r1.setOutlineColor(sf::Color(0, 229, 255, alpha(80.f + 90.f * p)));
            window.draw(r1);

            sf::RectangleShape r2({ 960.f, 610.f });
            r2.setPosition({ 20.f, 20.f });
            r2.setFillColor(sf::Color::Transparent);
            r2.setOutlineThickness(1.5f);
            r2.setOutlineColor(sf::Color(255, 64, 160, alpha(60.f + 80.f * (1.f - p))));
            window.draw(r2);

            const sf::Color jaune(255, 214, 10);
            qR(6.f, 6.f, 44.f, 6.f, jaune);      qR(6.f, 6.f, 6.f, 44.f, jaune);
            qR(950.f, 6.f, 44.f, 6.f, jaune);    qR(988.f, 6.f, 6.f, 44.f, jaune);
            qR(6.f, 638.f, 44.f, 6.f, jaune);    qR(6.f, 600.f, 6.f, 44.f, jaune);
            qR(950.f, 638.f, 44.f, 6.f, jaune);  qR(988.f, 600.f, 6.f, 44.f, jaune);
        };

    // Etiquette "NIVEAU n" posee sur un bouton de stage
    auto dessinerTagNiveau = [&](float x, float y, int n, sf::Color c)
        {
            qR(x + 3.f, y + 3.f, 84.f, 22.f, sf::Color(18, 8, 40));
            qR(x, y, 84.f, 22.f, c);
            sf::Text tg(font, "NIVEAU " + std::to_string(n), 13);
            tg.setStyle(sf::Text::Bold);
            tg.setFillColor(sf::Color(25, 10, 50));
            centrerTexte(tg, { x + 42.f, y + 11.f });
            window.draw(tg);
        };

    // Titres avec effet "glitch" (copies cyan et rose decalees)
    sf::Text titreCyan = titreMenu;
    titreCyan.setOutlineThickness(0.f);
    titreCyan.setFillColor(sf::Color(0, 229, 255, 170));
    sf::Text titreRose = titreMenu;
    titreRose.setOutlineThickness(0.f);
    titreRose.setFillColor(sf::Color(255, 64, 160, 170));

    sf::Text titreStagesCyan = titreStages;
    titreStagesCyan.setOutlineThickness(0.f);
    titreStagesCyan.setFillColor(sf::Color(0, 229, 255, 170));
    sf::Text titreStagesRose = titreStages;
    titreStagesRose.setOutlineThickness(0.f);
    titreStagesRose.setFillColor(sf::Color(255, 64, 160, 170));

    // Texte clignotant sous START
    sf::Text textePress(font, "- CLIQUE SUR START POUR JOUER -", 16);
    textePress.setStyle(sf::Text::Bold);
    textePress.setFillColor(sf::Color(0, 229, 255));
    centrerTexte(textePress, { 500.f, 392.f });

    // ---------------- MENUS : VILLE MODERNE (fond) ----------------

    auto dessinerVilleMenu = [&](float t)
        {
            const float sol = 585.f;

            // rangee du fond (plus claire)
            for (int i = 0; i < 18; i++)
            {
                float x = i * 58.f - 12.f;
                float bord = std::clamp((std::fabs(x + 27.f - 500.f) - 300.f) / 200.f, 0.f, 1.f);
                float h = 36.f + float((i * 41) % 34) + bord * 110.f;
                qR(x, sol - h, 54.f, h, sf::Color(54, 30, 96));
                qR(x, sol - h, 54.f, 3.f, sf::Color(96, 60, 150, 160));
            }

            // rangee de devant
            for (int i = 0; i < 14; i++)
            {
                const float w = 66.f;
                float x = i * 74.f - 20.f;
                float cx = x + w / 2.f;
                float bord = std::clamp((std::fabs(cx - 500.f) - 300.f) / 200.f, 0.f, 1.f);
                float h = 40.f + float((i * 37) % 40) + bord * 140.f;
                const sf::Color col(30, 16, 62);
                qR(x, sol - h, w, h, col);
                qR(x, sol - h, w, 3.f, sf::Color(130, 90, 200, 150));

                int rangs = static_cast<int>((h - 10.f) / 14.f);
                for (int r = 0; r < rangs; r++)
                    for (int c = 0; c < 4; c++)
                    {
                        int hs = (i * 13 + r * 7 + c * 3) % 9;
                        if (hs >= 4)
                            continue;
                        float fl = 0.5f + 0.5f * std::sin(t * 1.2f + i * 1.7f + r * 0.9f + c);
                        sf::Color wc = (hs % 2 == 0)
                            ? sf::Color(255, 214, 110, alpha(150.f + 80.f * fl))
                            : sf::Color(0, 229, 255, alpha(110.f + 70.f * fl));
                        qR(x + 8.f + c * 14.f, sol - h + 8.f + r * 14.f, 8.f, 8.f, wc);
                    }

                if (h > 120.f)                          // antenne + lumiere rouge
                {
                    qR(cx - 1.f, sol - h - 22.f, 2.f, 22.f, col);
                    qC(cx, sol - h - 24.f, 2.6f,
                        sf::Color(255, 64, 64, alpha(110.f + 145.f * (0.5f + 0.5f * std::sin(t * 3.f + i)))));
                }
            }

            // avenue en perspective
            qR(0.f, sol, 1000.f, 65.f, sf::Color(24, 12, 48));
            qP({ { 462.f, sol }, { 538.f, sol }, { 820.f, 650.f }, { 180.f, 650.f } }, sf::Color(40, 28, 72));
            qP({ { 456.f, sol }, { 462.f, sol }, { 180.f, 650.f }, { 120.f, 650.f } }, sf::Color(74, 52, 116));
            qP({ { 538.f, sol }, { 544.f, sol }, { 880.f, 650.f }, { 820.f, 650.f } }, sf::Color(74, 52, 116));
            for (int k = 0; k < 6; k++)                 // tirets qui defilent vers nous
            {
                float s0 = std::fmod(k / 6.f + t * 0.25f, 1.f);
                float s1 = std::min(1.f, s0 + 0.09f);
                float y0 = sol + 65.f * s0 * s0;
                float y1 = sol + 65.f * s1 * s1;
                float w0 = 1.f + 5.f * s0 * s0;
                float w1 = 1.f + 5.f * s1 * s1;
                qP({ { 500.f - w0, y0 }, { 500.f + w0, y0 }, { 500.f + w1, y1 }, { 500.f - w1, y1 } },
                    sf::Color(255, 255, 255, 170));
            }
        };

    sf::VertexArray vigHaut = degradeRect(0.f, 0.f, 1000.f, 70.f,
        sf::Color(0, 0, 0, 55), sf::Color(0, 0, 0, 0), true);
    sf::VertexArray vigBas = degradeRect(0.f, 570.f, 1000.f, 80.f,
        sf::Color(0, 0, 0, 0), sf::Color(0, 0, 0, 75), true);
    sf::VertexArray vigGauche = degradeRect(0.f, 0.f, 70.f, 650.f,
        sf::Color(0, 0, 0, 55), sf::Color(0, 0, 0, 0), false);
    sf::VertexArray vigDroite = degradeRect(930.f, 0.f, 70.f, 650.f,
        sf::Color(0, 0, 0, 0), sf::Color(0, 0, 0, 55), false);

    // Oiseaux qui traversent le ciel (ailes qui battent)
    auto dessinerOiseaux = [&](float t)
        {
            for (int b = 0; b < 3; b++)
            {
                float x = std::fmod(t * 28.f + b * 380.f, 1100.f) - 50.f;
                float y = 95.f + b * 32.f + 7.f * std::sin(t * 1.7f + b);
                float f = std::sin(t * 9.f + b * 2.f) * 22.f;
                sf::Color c(55, 65, 85, 200);
                qR(x, y, 8.f, 2.f, c, -18.f + f);
                qR(x, y, 8.f, 2.f, c, 198.f - f);
            }
        };

    // Etoile a 5 branches (pour le drapeau de TRI9 SALAMA)
    auto etoile5 = [&](float cx, float cy, float R, sf::Color c)
        {
            sf::ConvexShape s(10);
            for (int i = 0; i < 10; i++)
            {
                float a = -PI / 2.f + i * PI / 5.f;
                float r = (i % 2 == 0) ? R : R * 0.4f;
                s.setPoint(static_cast<std::size_t>(i), { cx + r * std::cos(a), cy + r * std::sin(a) });
            }
            s.setFillColor(c);
            window.draw(s);
        };

    // Drapeau marocain qui flotte (mat + tissu rouge ondule + etoile verte)
    auto dessinerDrapeau = [&](float x, float y, float t)
        {
            qR(x - 1.f, y - 4.f, 3.f, 64.f, sf::Color(150, 150, 160));
            qC(x, y - 5.f, 3.f, OR);
            for (int i = 0; i < 14; i++)
            {
                float w = 3.f * std::sin(t * 4.f - i * 0.6f);
                qR(x + 2.f + i * 2.5f, y + w, 2.7f, 22.f, sf::Color(193, 39, 45));
            }
            float wc = 3.f * std::sin(t * 4.f - 7.f * 0.6f);
            etoile5(x + 20.f, y + 11.f + wc, 6.f, sf::Color(0, 98, 51));
        };


    // TRI9 SALAMA : DECOR GRAPHIQUE + HUD  (RENDU UNIQUEMENT)


    const float T9_HORIZON = 250.f;
    const float T9_ECHELLE = 400.f;

    // Point monde -> ecran
    auto t9P = [&](float X, float Y, float Z) -> sf::Vector2f
        {
            return sf::Vector2f(500.f + T9_ECHELLE * X / Z,
                T9_HORIZON + T9_ECHELLE * (1.f - Y) / Z);
        };

    // Assombrit / eclaircit une couleur (k < 1 = plus sombre)
    auto t9Teinte = [](sf::Color c, float k, std::uint8_t a = 255)
        {
            return sf::Color(
                static_cast<std::uint8_t>(std::clamp(c.r * k, 0.f, 255.f)),
                static_cast<std::uint8_t>(std::clamp(c.g * k, 0.f, 255.f)),
                static_cast<std::uint8_t>(std::clamp(c.b * k, 0.f, 255.f)),
                a);
        };

    // Quadrilatere convexe (4 points ecran)
    auto t9Quad = [&](sf::Vector2f a, sf::Vector2f b, sf::Vector2f c, sf::Vector2f d, sf::Color col)
        {
            sf::ConvexShape s(4);
            s.setPoint(0, a);
            s.setPoint(1, b);
            s.setPoint(2, c);
            s.setPoint(3, d);
            s.setFillColor(col);
            window.draw(s);
        };

    // Polygone convexe quelconque (liste de points ecran)
    auto t9Poly = [&](const std::vector<sf::Vector2f>& pts, sf::Color col)
        {
            sf::ConvexShape s(pts.size());
            for (std::size_t i = 0; i < pts.size(); i++)
                s.setPoint(i, pts[i]);
            s.setFillColor(col);
            window.draw(s);
        };

    // Rectangle pose SUR LE SOL entre deux profondeurs : X0..X1 (lateral), Z0..Z1 (profondeur)
    auto t9Sol = [&](float X0, float X1, float Z0, float Z1, sf::Color col)
        {
            t9Quad(t9P(X0, 0.f, Z0), t9P(X1, 0.f, Z0), t9P(X1, 0.f, Z1), t9P(X0, 0.f, Z1), col);
        };

    // Trait epais entre deux points ecran
    auto t9Seg = [&](sf::Vector2f a, sf::Vector2f b, float ep, sf::Color col)
        {
            sf::Vector2f d = b - a;
            float len = std::sqrt(d.x * d.x + d.y * d.y);
            if (len < 0.01f)
                return;
            float ang = std::atan2(d.y, d.x) * 180.f / PI;
            sf::RectangleShape s({ len, ep });
            s.setOrigin({ 0.f, ep / 2.f });
            s.setPosition(a);
            s.setRotation(sf::degrees(ang));
            s.setFillColor(col);
            window.draw(s);
        };


    auto t9Immeuble = [&](int cote, float Xin, float Xout, float Z0, float Z1, float H,
        sf::Color facade, sf::Color flanc, sf::Color toit, bool boutique)
        {
            const float c = static_cast<float>(cote);
            const float sc0 = T9_ECHELLE / Z0;

            // ---- FACE AVANT ----
            const sf::Vector2f a = t9P(c * Xin, 0.f, Z0);
            const sf::Vector2f b = t9P(c * Xout, 0.f, Z0);
            const sf::Vector2f h = t9P(c * Xin, H, Z0);
            const float xg = std::min(a.x, b.x);
            const float xd = std::max(a.x, b.x);
            qR(xg, h.y, xd - xg, a.y - h.y, facade);
            qR(xg - 3.f, h.y - 0.08f * sc0, xd - xg + 6.f, 0.08f * sc0, toit);          // corniche
            qR(xg, a.y - 0.05f * sc0, xd - xg, 0.05f * sc0, t9Teinte(facade, 0.8f));     // socle

            for (int i = 0; ; i++)
            {
                const float x1 = Xin + 0.18f + i * 0.5f;
                if (x1 + 0.28f > Xout - 0.15f)
                    break;
                for (int j = 0; ; j++)
                {
                    const float y0 = 0.62f + j * 0.5f;
                    if (y0 + 0.3f > H - 0.12f)
                        break;
                    const sf::Vector2f p1 = t9P(c * x1, y0 + 0.3f, Z0);
                    const sf::Vector2f p2 = t9P(c * (x1 + 0.28f), y0, Z0);
                    const float wx = std::min(p1.x, p2.x);
                    const float ww = std::fabs(p2.x - p1.x);
                    const float wh = p2.y - p1.y;
                    const bool allume = ((i * 7 + j * 3 + cote * 5 + static_cast<int>(Z0 * 10.f)) % 5) == 0;
                    qR(wx - 2.f, p1.y - 2.f, ww + 4.f, wh + 4.f, t9Teinte(facade, 0.62f));
                    qR(wx, p1.y, ww, wh, allume ? sf::Color(255, 226, 150) : sf::Color(150, 198, 226));
                    qR(wx, p1.y, ww, wh * 0.35f, sf::Color(255, 255, 255, 50));
                    qR(wx + ww * 0.5f - 1.f, p1.y, 2.f, wh, t9Teinte(facade, 0.62f));
                    qR(wx - 3.f, p2.y, ww + 6.f, 3.f, t9Teinte(facade, 0.85f));
                }
            }

            // ---- FACE LATERALE (cote de la rue) ----
            const sf::Vector2f s0 = t9P(c * Xin, 0.f, Z0);
            const sf::Vector2f s1 = t9P(c * Xin, 0.f, Z1);
            const sf::Vector2f u1 = t9P(c * Xin, H, Z1);
            const sf::Vector2f u0 = t9P(c * Xin, H, Z0);
            t9Quad(s0, s1, u1, u0, flanc);
            t9Quad(u0, u1, t9P(c * Xin, H + 0.09f, Z1), t9P(c * Xin, H + 0.09f, Z0), toit);
            t9Quad(s0, s1, t9P(c * Xin, 0.06f, Z1), t9P(c * Xin, 0.06f, Z0), t9Teinte(flanc, 0.75f));

            for (int i = 0; ; i++)
            {
                const float z0 = Z0 + 0.14f + i * 0.34f;
                if (z0 + 0.2f > Z1 - 0.08f)
                    break;

                // vitrine du rez-de-chaussee
                if (boutique)
                {
                    t9Quad(t9P(c * Xin, 0.4f, z0 - 0.02f), t9P(c * Xin, 0.4f, z0 + 0.22f),
                        t9P(c * Xin, 0.08f, z0 + 0.22f), t9P(c * Xin, 0.08f, z0 - 0.02f),
                        t9Teinte(flanc, 0.55f));
                    t9Quad(t9P(c * Xin, 0.37f, z0), t9P(c * Xin, 0.37f, z0 + 0.2f),
                        t9P(c * Xin, 0.1f, z0 + 0.2f), t9P(c * Xin, 0.1f, z0),
                        sf::Color(255, 232, 170));
                }

                for (int j = 0; ; j++)
                {
                    const float y0 = 0.62f + j * 0.5f;
                    if (y0 + 0.3f > H - 0.12f)
                        break;
                    const bool allume = ((i * 5 + j * 3 + cote * 3 + static_cast<int>(Z0 * 10.f)) % 4) == 0;
                    // cadre
                    t9Quad(t9P(c * Xin, y0 - 0.03f, z0 - 0.025f), t9P(c * Xin, y0 - 0.03f, z0 + 0.225f),
                        t9P(c * Xin, y0 + 0.33f, z0 + 0.225f), t9P(c * Xin, y0 + 0.33f, z0 - 0.025f),
                        t9Teinte(flanc, 0.6f));
                    // vitre
                    t9Quad(t9P(c * Xin, y0, z0), t9P(c * Xin, y0, z0 + 0.2f),
                        t9P(c * Xin, y0 + 0.3f, z0 + 0.2f), t9P(c * Xin, y0 + 0.3f, z0),
                        allume ? sf::Color(255, 220, 140) : sf::Color(132, 182, 214));
                }
            }
        };


    auto t9Arbre = [&](float x, float y, float s, sf::Color feuille)
        {
            qC(x, y, 22.f * s, sf::Color(0, 0, 0, 50), 1.f, 0.18f);
            qR(x - 3.5f * s, y - 50.f * s, 7.f * s, 50.f * s, sf::Color(116, 80, 54));
            qC(x - 16.f * s, y - 56.f * s, 17.f * s, t9Teinte(feuille, 0.86f));
            qC(x + 16.f * s, y - 58.f * s, 18.f * s, t9Teinte(feuille, 0.9f));
            qC(x, y - 70.f * s, 24.f * s, feuille);
            qC(x - 6.f * s, y - 78.f * s, 13.f * s, t9Teinte(feuille, 1.18f));
        };

    auto t9Lampadaire = [&](float x, float y, float s)
        {
            qC(x, y, 9.f * s, sf::Color(0, 0, 0, 40), 1.f, 0.2f);
            qR(x - 2.f * s, y - 120.f * s, 4.f * s, 120.f * s, sf::Color(52, 58, 70));
            qR(x - 5.f * s, y - 6.f * s, 10.f * s, 6.f * s, sf::Color(40, 44, 54));
            qR(x - 2.f * s, y - 122.f * s, 24.f * s, 3.f * s, sf::Color(52, 58, 70));
            qC(x + 21.f * s, y - 116.f * s, 17.f * s, sf::Color(255, 230, 150, 38));
            qC(x + 21.f * s, y - 116.f * s, 5.f * s, sf::Color(255, 232, 160));
        };

    auto t9Nuage = [&](float x, float y, float s)
        {
            const sf::Color b(255, 255, 255, 235);
            qC(x, y, 20.f * s, b, 1.4f, 0.8f);
            qC(x + 22.f * s, y - 8.f * s, 17.f * s, b, 1.2f, 0.9f);
            qC(x - 24.f * s, y + 2.f * s, 14.f * s, b, 1.3f, 0.8f);
            qC(x + 4.f * s, y + 6.f * s, 16.f * s, sf::Color(238, 245, 252, 235), 2.2f, 0.5f);
        };

    // ------------------------------------------------------------------------
    // PIETON (vu de face). (cx, by) = pieds ; s = taille (1.0 = 100 px de haut)
    // ------------------------------------------------------------------------
    auto t9Pieton = [&](float cx, float by, float s, sf::Color haut, sf::Color bas,
        sf::Color cheveux, float t, float phase, bool sac, bool marche)
        {
            const sf::Color peau(236, 188, 148);
            const float sw = marche ? 5.f * s * std::sin(t * 5.f + phase) : 0.f;
            qC(cx, by, 18.f * s, sf::Color(0, 0, 0, 50), 1.f, 0.18f);
            if (sac)
                qR(cx + 7.f * s, by - 66.f * s, 14.f * s, 26.f * s, sf::Color(230, 70, 60));
            qR(cx - 10.f * s + sw, by - 34.f * s, 9.f * s, 34.f * s, bas);
            qR(cx + 1.f * s - sw, by - 34.f * s, 9.f * s, 34.f * s, bas);
            qR(cx - 11.f * s + sw, by - 4.f * s, 11.f * s, 4.f * s, sf::Color(40, 36, 40));
            qR(cx + 1.f * s - sw, by - 4.f * s, 11.f * s, 4.f * s, sf::Color(40, 36, 40));
            qR(cx - 13.f * s, by - 68.f * s, 26.f * s, 36.f * s, haut);
            qR(cx - 19.f * s, by - 66.f * s - sw * 0.3f, 7.f * s, 26.f * s, haut);
            qR(cx + 12.f * s, by - 66.f * s + sw * 0.3f, 7.f * s, 26.f * s, haut);
            qC(cx - 15.5f * s, by - 38.f * s - sw * 0.3f, 3.5f * s, peau);
            qC(cx + 15.5f * s, by - 38.f * s + sw * 0.3f, 3.5f * s, peau);
            qR(cx - 4.f * s, by - 74.f * s, 8.f * s, 7.f * s, peau);
            qC(cx, by - 84.f * s, 12.f * s, peau);
            qC(cx, by - 91.f * s, 12.5f * s, cheveux, 1.f, 0.6f);
            qC(cx - 4.f * s, by - 82.f * s, 1.5f * s, sf::Color(40, 30, 30));
            qC(cx + 4.f * s, by - 82.f * s, 1.5f * s, sf::Color(40, 30, 30));
        };


    // VOITURE (vue de face ou de dos), eventuellement inclinee (collision).

    auto t9Voiture = [&](float cx, float by, float w, float angDeg, sf::Color col,
        bool avant, float t, bool alerte)
        {
            const float s = w / 100.f;
            const float a = angDeg * PI / 180.f;
            const float ca = std::cos(a);
            const float sa = std::sin(a);
            auto loc = [&](float x, float y) -> sf::Vector2f
                {
                    const float lx = x * s;
                    const float ly = y * s;
                    return sf::Vector2f(cx + lx * ca - ly * sa, by + lx * sa + ly * ca);
                };
            auto rc = [&](float x, float y, float ww, float hh, sf::Color c)
                {
                    t9Quad(loc(x, y), loc(x + ww, y), loc(x + ww, y + hh), loc(x, y + hh), c);
                };

            qC(cx, by + 2.f * s, 58.f * s, sf::Color(0, 0, 0, 70), 1.f, 0.12f);
            rc(-46.f, -17.f, 16.f, 17.f, sf::Color(24, 24, 30));                      // roues
            rc(30.f, -17.f, 16.f, 17.f, sf::Color(24, 24, 30));
            rc(-50.f, -46.f, 100.f, 32.f, col);                                       // caisse
            rc(-48.f, -44.f, 96.f, 5.f, sf::Color(255, 255, 255, 60));
            t9Quad(loc(-40.f, -46.f), loc(40.f, -46.f), loc(30.f, -76.f), loc(-30.f, -76.f),
                t9Teinte(col, 0.72f));                                                // habitacle
            t9Quad(loc(-34.f, -48.f), loc(34.f, -48.f), loc(26.f, -72.f), loc(-26.f, -72.f),
                sf::Color(170, 214, 234));                                            // vitre
            t9Quad(loc(-28.f, -50.f), loc(-14.f, -50.f), loc(-8.f, -72.f), loc(-22.f, -72.f),
                sf::Color(235, 248, 255, 110));                                       // reflet
            rc(-52.f, -22.f, 104.f, 9.f, sf::Color(66, 68, 78));                      // pare-chocs

            if (avant)
            {
                rc(-14.f, -38.f, 28.f, 12.f, sf::Color(40, 42, 50));                  // calandre
                const sf::Vector2f f1 = loc(-38.f, -35.f);
                const sf::Vector2f f2 = loc(38.f, -35.f);
                qC(f1.x, f1.y, 7.f * s, sf::Color(255, 246, 196));
                qC(f2.x, f2.y, 7.f * s, sf::Color(255, 246, 196));
            }
            else
            {
                rc(-48.f, -40.f, 17.f, 10.f, sf::Color(224, 38, 44));                 // feux arriere
                rc(31.f, -40.f, 17.f, 10.f, sf::Color(224, 38, 44));
                rc(-11.f, -36.f, 22.f, 10.f, sf::Color(246, 246, 238));               // plaque
                rc(-8.f, -33.f, 16.f, 3.f, sf::Color(70, 70, 80));
            }

            if (alerte && std::sin(t * 8.f) > 0.f)
            {
                const sf::Vector2f h1 = loc(-40.f, -35.f);
                const sf::Vector2f h2 = loc(40.f, -35.f);
                qC(h1.x, h1.y, 17.f * s, sf::Color(255, 160, 30, 130));
                qC(h2.x, h2.y, 17.f * s, sf::Color(255, 160, 30, 130));
                qC(h1.x, h1.y, 6.f * s, sf::Color(255, 200, 60));
                qC(h2.x, h2.y, 6.f * s, sf::Color(255, 200, 60));
            }
        };


    // BUS (vue de face). (cx, by) = milieu du bas ; w = largeur
    // ------------------------------------------------------------------------
    auto t9Bus = [&](float cx, float by, float w, sf::Color col)
        {
            const float s = w / 100.f;
            const sf::Color sombre = t9Teinte(col, 0.7f);
            qC(cx, by + 2.f * s, 60.f * s, sf::Color(0, 0, 0, 70), 1.f, 0.1f);
            qR(cx - 44.f * s, by - 16.f * s, 16.f * s, 16.f * s, sf::Color(24, 24, 30));
            qR(cx + 28.f * s, by - 16.f * s, 16.f * s, 16.f * s, sf::Color(24, 24, 30));
            qR(cx - 50.f * s, by - 126.f * s, 100.f * s, 112.f * s, col);
            qR(cx - 50.f * s, by - 130.f * s, 100.f * s, 6.f * s, sombre);
            qR(cx - 44.f * s, by - 112.f * s, 88.f * s, 50.f * s, sf::Color(170, 214, 234));
            qR(cx - 1.f * s, by - 112.f * s, 2.f * s, 50.f * s, sombre);
            qR(cx - 40.f * s, by - 110.f * s, 12.f * s, 46.f * s, sf::Color(235, 248, 255, 80));
            qR(cx - 30.f * s, by - 122.f * s, 60.f * s, 9.f * s, sf::Color(20, 20, 28));
            for (int i = 0; i < 6; i++)
                qR(cx - 26.f * s + i * 9.f * s, by - 120.f * s, 5.f * s, 4.f * s, sf::Color(255, 170, 40));
            qR(cx - 50.f * s, by - 58.f * s, 100.f * s, 7.f * s, t9Teinte(col, 1.2f));
            qR(cx - 52.f * s, by - 34.f * s, 104.f * s, 20.f * s, sf::Color(62, 64, 72));
            qR(cx - 14.f * s, by - 44.f * s, 28.f * s, 10.f * s, sf::Color(40, 42, 50));
            qC(cx - 38.f * s, by - 44.f * s, 6.f * s, sf::Color(255, 246, 196));
            qC(cx + 38.f * s, by - 44.f * s, 6.f * s, sf::Color(255, 246, 196));
            qR(cx - 58.f * s, by - 100.f * s, 8.f * s, 20.f * s, sf::Color(50, 52, 60));
            qR(cx + 50.f * s, by - 100.f * s, 8.f * s, 20.f * s, sf::Color(50, 52, 60));
        };

    // ------------------------------------------------------------------------
    // VOITURE VUE DE PROFIL (circule sur la rue transversale, tournee vers la gauche)
    // ------------------------------------------------------------------------
    auto t9VoitureCote = [&](float cx, float by, float w, sf::Color col)
        {
            const float s = w / 100.f;
            qC(cx, by + 2.f * s, 58.f * s, sf::Color(0, 0, 0, 70), 1.f, 0.1f);
            qR(cx - 50.f * s, by - 32.f * s, 100.f * s, 20.f * s, col);
            t9Poly({ { cx - 30.f * s, by - 32.f * s }, { cx - 18.f * s, by - 54.f * s },
                { cx + 20.f * s, by - 54.f * s }, { cx + 36.f * s, by - 32.f * s } }, t9Teinte(col, 0.78f));
            t9Poly({ { cx - 25.f * s, by - 34.f * s }, { cx - 16.f * s, by - 50.f * s },
                { cx - 1.f * s, by - 50.f * s }, { cx - 1.f * s, by - 34.f * s } }, sf::Color(170, 214, 234));
            t9Poly({ { cx + 3.f * s, by - 34.f * s }, { cx + 3.f * s, by - 50.f * s },
                { cx + 18.f * s, by - 50.f * s }, { cx + 30.f * s, by - 34.f * s } }, sf::Color(170, 214, 234));
            qR(cx - 50.f * s, by - 20.f * s, 100.f * s, 6.f * s, sf::Color(66, 68, 78));
            qR(cx - 52.f * s, by - 28.f * s, 5.f * s, 8.f * s, sf::Color(255, 240, 180));
            qR(cx + 47.f * s, by - 28.f * s, 5.f * s, 8.f * s, sf::Color(224, 38, 44));
            const float rx[2] = { -30.f, 30.f };
            for (int i = 0; i < 2; i++)
            {
                qC(cx + rx[i] * s, by - 12.f * s, 12.f * s, sf::Color(24, 24, 30));
                qC(cx + rx[i] * s, by - 12.f * s, 6.f * s, sf::Color(196, 200, 208));
            }
        };

    // ------------------------------------------------------------------------
    // TRI9 SALAMA : ETAT DU GAMEPLAY
    // Indices : 0 CASQUE, 1 PANNEAUX, 2 BARRIERES, 3 PIECES FEU, 4 MARQUAGE
    // (-1 = aucun equipement selectionne). L'equipement i corrige le danger i.
    // ------------------------------------------------------------------------
    const char* const t9NomsEquip[5] = { "CASQUE", "PANNEAUX", "BARRIERES", "PIECES FEU", "MARQUAGE" };
    int t9EquipChoisi = -1;                                   // equipement en main (-1 = aucun)
    bool t9Corrige[5] = { false, false, false, false, false };  // etat de chaque danger
    float t9TempsCorrection[5] = { 0.f, 0.f, 0.f, 0.f, 0.f };   // pour l'effet de reparation
    int t9Score = 0;                                          // +100 par danger corrige
    int t9NbCorriges = 0;                                     // 0..5
    bool t9Termine = false;                                   // true quand les 5 dangers sont corriges
    float t9TempsFin = 0.f;                                   // instant de la victoire (horlogeMenu)
    bool t9Actif = false;                                     // true tant qu'on est dans TRI9 (sert a la remise a zero)

    // ------------------------------------------------------------------------
    // MOTO VUE DE PROFIL (tournee vers la gauche) avec un motard SANS CASQUE :
    // cheveux au vent. (cx, by) = sol entre les roues ; s = taille (1.0 = ~125 px de haut)
    // ------------------------------------------------------------------------
    auto t9Moto = [&](float cx, float by, float s, float t)
        {
            const sf::Color peau(236, 188, 148);
            const sf::Color blouson(222, 76, 52);
            const sf::Color jean(46, 62, 112);
            const sf::Color cheveux(48, 32, 26);
            auto Pm = [&](float x, float y) -> sf::Vector2f
                {
                    return sf::Vector2f(cx + x * s, by + y * s);
                };

            qC(cx, by + 2.f * s, 62.f * s, sf::Color(0, 0, 0, 60), 1.f, 0.1f);

            // traits de vitesse derriere la moto
            for (int k = 0; k < 4; k++)
            {
                float p = std::fmod(t * 1.6f + k * 0.25f, 1.f);
                qR(cx + (50.f + p * 60.f) * s, by + (-104.f + k * 24.f) * s, 22.f * s, 2.f * s,
                    sf::Color(255, 255, 255, alpha(150.f * (1.f - p))));
            }

            // roues
            const float wx[2] = { -40.f, 40.f };
            for (int i = 0; i < 2; i++)
            {
                const sf::Vector2f c = Pm(wx[i], -17.f);
                qC(c.x, c.y, 17.f * s, sf::Color(26, 26, 30));
                qC(c.x, c.y, 11.f * s, sf::Color(200, 205, 212));
                qC(c.x, c.y, 5.f * s, sf::Color(80, 84, 92));
            }

            // fourche, guidon, phare
            t9Seg(Pm(-34.f, -60.f), Pm(-40.f, -17.f), 5.f * s, sf::Color(160, 165, 172));
            t9Seg(Pm(-36.f, -62.f), Pm(-22.f, -65.f), 3.f * s, sf::Color(40, 42, 50));
            const sf::Vector2f ph = Pm(-45.f, -52.f);
            qC(ph.x, ph.y, 12.f * s, sf::Color(255, 240, 170, 50));
            qC(ph.x, ph.y, 6.f * s, sf::Color(255, 240, 160));

            // carrosserie, reservoir, selle, garde-boue arriere, pot d'echappement
            t9Poly({ Pm(-30.f, -30.f), Pm(-12.f, -52.f), Pm(8.f, -50.f), Pm(30.f, -44.f),
                Pm(40.f, -24.f), Pm(0.f, -16.f) }, sf::Color(190, 40, 48));
            t9Poly({ Pm(-24.f, -52.f), Pm(-6.f, -58.f), Pm(4.f, -50.f), Pm(-18.f, -44.f) },
                sf::Color(236, 70, 76));
            qR(cx + 4.f * s, by - 52.f * s, 34.f * s, 7.f * s, sf::Color(34, 34, 40));
            t9Poly({ Pm(36.f, -44.f), Pm(50.f, -40.f), Pm(46.f, -34.f), Pm(34.f, -38.f) },
                sf::Color(190, 40, 48));
            const sf::Vector2f fl = Pm(49.f, -39.f);
            qC(fl.x, fl.y, 3.f * s, sf::Color(255, 60, 60));
            qR(cx + 6.f * s, by - 14.f * s, 34.f * s, 5.f * s, sf::Color(200, 205, 212), -4.f);

            // motard : jambes, torse penche, bras, tete
            t9Seg(Pm(18.f, -56.f), Pm(-4.f, -42.f), 12.f * s, jean);
            t9Seg(Pm(-4.f, -42.f), Pm(6.f, -20.f), 10.f * s, jean);
            qR(cx + 0.f * s, by - 22.f * s, 14.f * s, 7.f * s, sf::Color(35, 30, 32));
            t9Poly({ Pm(10.f, -56.f), Pm(26.f, -56.f), Pm(-2.f, -98.f), Pm(-18.f, -92.f) }, blouson);
            t9Seg(Pm(-10.f, -92.f), Pm(-24.f, -64.f), 9.f * s, blouson);
            const sf::Vector2f main = Pm(-24.f, -64.f);
            qC(main.x, main.y, 4.5f * s, peau);

            t9Seg(Pm(-8.f, -96.f), Pm(-11.f, -104.f), 8.f * s, peau);
            const sf::Vector2f tete = Pm(-12.f, -110.f);
            qC(tete.x, tete.y, 12.f * s, peau);                                       // tete nue
            t9Poly({ Pm(-23.f, -110.f), Pm(-29.f, -105.f), Pm(-23.f, -104.f) }, peau); // nez
            const sf::Vector2f oeil = Pm(-18.f, -112.f);
            qC(oeil.x, oeil.y, 1.6f * s, sf::Color(30, 24, 24));
            t9Seg(Pm(-22.f, -100.f), Pm(-17.f, -100.f), 1.4f * s, sf::Color(160, 80, 80));
            const sf::Vector2f oreille = Pm(-7.f, -108.f);
            qC(oreille.x, oreille.y, 3.f * s, sf::Color(214, 164, 126));
            if (!t9Corrige[0])
            {
                const sf::Vector2f chev = Pm(-8.f, -113.f);
                qC(chev.x, chev.y, 12.f * s, cheveux, 1.05f, 0.85f);                       // cheveux
                for (int k = 0; k < 5; k++)                                               // meches au vent
                {
                    const float fl2 = std::sin(t * 10.f + k) * 3.f;
                    const float fl3 = std::cos(t * 9.f + k * 1.4f) * 3.f;
                    t9Poly({ Pm(0.f, -118.f + k * 4.f), Pm(0.f, -114.f + k * 4.f),
                        Pm(24.f + 6.f * k + fl2, -121.f + k * 5.f + fl3) }, cheveux);
                }
            }
            else
            {
                // DANGER CORRIGE : le motard porte un casque (calotte rouge, visiere sombre, bande blanche)
                const sf::Color casque(236, 72, 52);
                std::vector<sf::Vector2f> calotte;
                for (int k = 0; k <= 10; k++)
                {
                    const float a = (162.5f - k * 14.5f) * PI / 180.f;     // de 162,5 a 17,5 degres
                    calotte.push_back(Pm(-11.f + 15.f * std::cos(a), -111.f - 15.f * std::sin(a)));
                }
                t9Poly(calotte, casque);                                                     // calotte
                t9Poly({ Pm(-9.f, -116.f), Pm(3.3f, -116.f), Pm(2.5f, -104.f),
                    Pm(-3.f, -96.5f), Pm(-9.f, -100.f) }, t9Teinte(casque, 0.85f));          // arriere du casque
                t9Seg(Pm(-12.f, -125.5f), Pm(-11.f, -116.f), 3.f * s, sf::Color(250, 250, 246));   // bande blanche
                t9Poly({ Pm(-31.f, -113.5f), Pm(-13.f, -118.f), Pm(-13.f, -115.f),
                    Pm(-29.f, -111.5f) }, sf::Color(40, 50, 70));                            // visiere
                t9Seg(Pm(-8.f, -104.f), Pm(-15.f, -98.5f), 1.6f * s, sf::Color(40, 44, 54));       // jugulaire
                const sf::Vector2f reflet = Pm(-17.f, -121.f);
                qC(reflet.x, reflet.y, 2.6f * s, sf::Color(255, 255, 255, 140));                    // reflet
            }
        };

    // ------------------------------------------------------------------------
    // Elements pre-construits du decor TRI9 SALAMA
    // ------------------------------------------------------------------------
    sf::VertexArray t9Ciel = degradeRect(0.f, 0.f, 1000.f, 262.f,
        sf::Color(84, 160, 226), sf::Color(206, 234, 246), true);
    sf::VertexArray t9Brume = degradeRect(0.f, 250.f, 1000.f, 80.f,
        sf::Color(222, 238, 248, 175), sf::Color(222, 238, 248, 0), true);
    sf::VertexArray t9OmbreHaut = degradeRect(0.f, 0.f, 1000.f, 90.f,
        sf::Color(8, 18, 40, 120), sf::Color(8, 18, 40, 0), true);
    sf::VertexArray t9OmbreBas = degradeRect(0.f, 570.f, 1000.f, 80.f,
        sf::Color(8, 18, 40, 0), sf::Color(8, 18, 40, 130), true);

    // Textes de la scene (enseignes et panneaux)  [le mot "ECOLE" a ete supprime]
    sf::Text t9TexteBoul(font, "BOULANGERIE", 15);
    t9TexteBoul.setStyle(sf::Text::Bold);
    t9TexteBoul.setFillColor(sf::Color(255, 226, 150));
    centrerTexte(t9TexteBoul, { 917.f, 349.f });

    sf::Text t9TexteStop(font, "STOP", 8);
    t9TexteStop.setStyle(sf::Text::Bold);
    t9TexteStop.setFillColor(sf::Color::White);
    centrerTexte(t9TexteStop, { 360.f, 314.f });

    sf::Text t9Texte30(font, "30", 14);
    t9Texte30.setStyle(sf::Text::Bold);
    t9Texte30.setFillColor(sf::Color(30, 30, 40));
    centrerTexte(t9Texte30, { 232.f, 360.f });

    // ---- HUD (haut) : meme esprit que QATRA, couleurs "securite routiere" ----
    sf::RectangleShape t9HudOmbre({ 760.f, 72.f });
    t9HudOmbre.setPosition({ 124.f, 10.f });
    t9HudOmbre.setFillColor(sf::Color(0, 0, 0, 80));

    sf::RectangleShape t9HudFond({ 760.f, 72.f });
    t9HudFond.setPosition({ 120.f, 6.f });
    t9HudFond.setFillColor(sf::Color(18, 34, 66, 238));
    t9HudFond.setOutlineThickness(3.f);
    t9HudFond.setOutlineColor(sf::Color(240, 200, 90));

    sf::RectangleShape t9HudBarre({ 10.f, 72.f });
    t9HudBarre.setPosition({ 120.f, 6.f });
    t9HudBarre.setFillColor(sf::Color(255, 140, 40));

    sf::Text t9HudTitre(font, L"Mission Route S\u00FBre", 22);
    t9HudTitre.setStyle(sf::Text::Bold);
    t9HudTitre.setFillColor(sf::Color(255, 215, 90));
    t9HudTitre.setPosition({ 176.f, 6.f });

    sf::Text t9HudObjectif(font, L"OBJECTIF : S\u00C9CURISER LA ROUTE", 15);
    t9HudObjectif.setFillColor(sf::Color(240, 215, 130));
    t9HudObjectif.setPosition({ 176.f, 36.f });

    sf::Text t9HudScore(font, "SCORE : 0", 16);
    t9HudScore.setStyle(sf::Text::Bold);
    t9HudScore.setFillColor(sf::Color::White);
    {
        sf::FloatRect b = t9HudScore.getLocalBounds();
        t9HudScore.setOrigin({ b.position.x + b.size.x, 0.f });
        t9HudScore.setPosition({ 860.f, 11.f });
    }

    sf::Text t9HudDangers(font, "DANGERS : 0 / 5", 15);
    t9HudDangers.setFillColor(sf::Color(240, 215, 130));
    {
        sf::FloatRect b = t9HudDangers.getLocalBounds();
        t9HudDangers.setOrigin({ b.position.x + b.size.x, 0.f });
        t9HudDangers.setPosition({ 860.f, 37.f });
    }

    sf::RectangleShape t9HudProgressFond({ 716.f, 8.f });
    t9HudProgressFond.setPosition({ 142.f, 62.f });
    t9HudProgressFond.setFillColor(sf::Color(0, 0, 0, 110));

    sf::RectangleShape t9HudProgress({ 0.f, 8.f });                  // vide : pas de logique pour l'instant
    t9HudProgress.setPosition({ 142.f, 62.f });
    t9HudProgress.setFillColor(sf::Color(255, 140, 40));

    // ---- Espace pour les futurs messages ----
    sf::Text t9Message(font, "OBSERVE BIEN LA RUE : 5 DANGERS T'ATTENDENT !", 14);
    t9Message.setFillColor(sf::Color::White);
    centrerTexte(t9Message, { 514.f, 103.f });

    // ---- Barre d'equipements (bas) ----
    sf::Text t9EquipTitre(font, "EQUIPEMENTS", 14);
    t9EquipTitre.setStyle(sf::Text::Bold);
    t9EquipTitre.setFillColor(sf::Color(255, 215, 90));
    t9EquipTitre.setPosition({ 52.f, 604.f });

    std::vector<sf::Text> t9Etiquettes;
    {
        const char* nomsEquip[5] = { "CASQUE", "PANNEAUX", "BARRIERES", "PIECES FEU", "MARQUAGE" };
        for (int i = 0; i < 5; i++)
        {
            sf::Text e(font, nomsEquip[i], 13);
            e.setStyle(sf::Text::Bold);
            e.setFillColor(sf::Color(240, 224, 160));
            e.setPosition({ 186.f + i * 156.f + 54.f, 602.f });
            t9Etiquettes.push_back(e);
        }
    }

    // ------------------------------------------------------------------------
    // dessinerTri9 : dessine TOUTE la scene TRI9 SALAMA (t = temps en secondes).
    // Ordre de dessin : de l'arriere vers l'avant.
    // Les dangers corriges (t9Corrige) sont dessines "repares" ; les clics sont geres dans la boucle.
    // ------------------------------------------------------------------------
    auto dessinerTri9 = [&](float t)
        {
            const sf::Color asphalte(76, 80, 92);
            const sf::Color sol(188, 184, 172);
            const sf::Color trottoir(214, 210, 198);
            const sf::Color bord(234, 230, 218);
            const sf::Color blanc(240, 240, 236);

            // ================= 1. CIEL =================
            window.draw(t9Ciel);
            qC(880.f, 150.f, 80.f, sf::Color(255, 240, 170, 34));
            qC(880.f, 150.f, 52.f, sf::Color(255, 232, 140, 80));
            qC(880.f, 150.f, 32.f, sf::Color(255, 224, 100));
            for (int i = 0; i < 4; i++)
            {
                const float base = 120.f + i * 270.f;
                const float x = std::fmod(base + t * (4.f + i * 1.5f) + 160.f, 1320.f) - 160.f;
                t9Nuage(x, 118.f + (i % 2) * 34.f + 6.f * (i % 3), 0.9f + 0.18f * (i % 3));
            }
            dessinerOiseaux(t);

            // ================= 2. HORIZON LOINTAIN =================
            for (int i = 0; i < 20; i++)
            {
                const float x = i * 54.f - 12.f;
                const float h = 26.f + static_cast<float>((i * 47) % 62);
                qR(x, 282.f - h, 50.f, h + 2.f, sf::Color(176, 202, 226));
                qR(x, 282.f - h, 50.f, 3.f, sf::Color(196, 216, 236));
                if (i % 4 == 2)
                    qC(x + 25.f, 282.f - h, 14.f, sf::Color(176, 202, 226), 1.f, 1.f, 24);
            }
            for (int i = 0; i < 15; i++)
            {
                const float x = i * 72.f - 24.f;
                const float h = 40.f + static_cast<float>((i * 61) % 78);
                const sf::Color col(148, 176, 206);
                qR(x, 297.f - h, 66.f, h + 2.f, col);
                qR(x, 297.f - h, 66.f, 4.f, sf::Color(170, 196, 220));
                for (int k = 0; k < 3; k++)
                    for (int m = 0; m < static_cast<int>(h / 18.f) - 1; m++)
                        qR(x + 10.f + k * 18.f, 297.f - h + 12.f + m * 16.f, 7.f, 8.f,
                            sf::Color(205, 224, 240, 150));
                if (i == 3 || i == 10)                                  // minaret + tour
                {
                    qR(x + 26.f, 297.f - h - 44.f, 12.f, 45.f, col);
                    qP({ { x + 24.f, 297.f - h - 44.f }, { x + 40.f, 297.f - h - 44.f },
                        { x + 32.f, 297.f - h - 58.f } }, col);
                }
            }

            // ================= 3. SOL, ROUTES, MARQUAGES =================
            qR(0.f, 250.f, 1000.f, 400.f, sol);
            t9Sol(-1.8f, -1.2f, 1.0f, 60.f, trottoir);
            t9Sol(1.2f, 1.8f, 1.0f, 60.f, trottoir);
            // pelouse a gauche (a la place de l'immeuble gris supprime)
            t9Sol(-6.f, -1.8f, 1.0f, 2.2f, sf::Color(122, 186, 108));
            for (float z = 1.0f; z < 14.f; z *= 1.16f)                   // joints de dalles
            {
                t9Sol(-1.8f, -1.2f, z, z * 1.012f, sf::Color(190, 186, 174));
                t9Sol(1.2f, 1.8f, z, z * 1.012f, sf::Color(190, 186, 174));
            }

            // ombres des batiments sur le trottoir et la chaussee
            t9Sol(-1.8f, -1.4f, 2.2f, 4.2f, sf::Color(0, 0, 0, 40));
            t9Sol(1.4f, 1.8f, 2.2f, 4.2f, sf::Color(0, 0, 0, 40));
            t9Sol(-1.8f, -1.45f, 4.7f, 7.2f, sf::Color(0, 0, 0, 40));
            t9Sol(1.45f, 1.8f, 4.7f, 7.2f, sf::Color(0, 0, 0, 40));

            // avenue + rues transversales (proche, lointaine, derriere le rond-point)
            t9Sol(-1.2f, 1.2f, 1.0f, 60.f, asphalte);
            t9Sol(-12.f, 12.f, 1.6f, 2.1f, asphalte);
            t9Sol(-12.f, 12.f, 4.2f, 4.7f, asphalte);
            t9Sol(-40.f, 40.f, 8.3f, 9.3f, asphalte);
            t9Sol(-8.f, -1.2f, 2.1f, 2.2f, trottoir);                    // trottoir devant le batiment jaune
            t9Sol(1.2f, 8.f, 2.1f, 2.2f, trottoir);                      // trottoir devant la boulangerie
            t9Sol(-1.2f, 1.2f, 1.0f, 1.6f, t9Teinte(asphalte, 1.05f));

            // bordures de trottoir et lignes de rive (coupees aux carrefours)
            const float segs[3][2] = { { 1.0f, 1.6f }, { 2.1f, 4.2f }, { 4.7f, 60.f } };
            for (const auto& sg : segs)
            {
                t9Sol(-1.23f, -1.2f, sg[0], sg[1], bord);
                t9Sol(1.2f, 1.23f, sg[0], sg[1], bord);
            }
            const float rives[3][2] = { { 1.0f, 1.6f }, { 2.1f, 4.2f }, { 4.7f, 4.85f } };
            for (const auto& sg : rives)
            {
                t9Sol(-1.13f, -1.11f, sg[0], sg[1], sf::Color(240, 240, 236, 200));
                t9Sol(1.11f, 1.13f, sg[0], sg[1], sf::Color(240, 240, 236, 200));
            }

            // ligne centrale en tirets
            for (float z = 1.0f; z < 4.8f; z *= 1.2f)
            {
                const float z1 = z * 1.1f;
                const bool coupe = (z1 > 1.6f && z < 2.1f) || (z1 > 4.2f && z < 4.7f);
                if (!coupe)
                    t9Sol(-0.022f, 0.022f, z, z1, blanc);
            }

            // lignes d'arret avant le carrefour
            t9Sol(0.05f, 1.1f, 1.52f, 1.58f, blanc);
            t9Sol(-1.1f, -0.05f, 2.12f, 2.18f, blanc);

            // passage pour pietons EXISTANT : avant le rond-point
            for (int i = 0; i < 10; i++)
            {
                const float x = -1.1f + i * 0.22f;
                t9Sol(x, x + 0.12f, 3.55f, 3.95f, blanc);
            }
            // passage pour pietons EXISTANT : devant le batiment jaune (traverse la rue transversale)
            for (int k = 0; k < 6; k++)
            {
                const float z = 1.64f + k * 0.08f;
                t9Sol(-2.5f, -2.0f, z, z + 0.04f, blanc);
            }

            // ZONE SANS PASSAGE PIETON (avenue, premier plan) : chaussee nue,
            // seulement les bateaux de trottoir jaunes (picots) de chaque cote
            for (int side = 0; side < 2; side++)
            {
                const float xa = (side == 0) ? -1.5f : 1.2f;
                const float xb = (side == 0) ? -1.2f : 1.5f;
                t9Sol(xa, xb, 1.30f, 1.52f, sf::Color(236, 200, 60));
                for (int k = 0; k < 5; k++)
                    t9Sol(xa, xb, 1.32f + k * 0.04f, 1.34f + k * 0.04f, sf::Color(196, 160, 36));
            }

            // ---- DANGER CORRIGE (MARQUAGE) : passage pieton trace dans la zone qui en manquait ----
            // (meme principe que les passages existants ; les bandes apparaissent l'une apres l'autre)
            if (t9Corrige[4])
            {
                const int nbBandes = std::min(10, static_cast<int>((t - t9TempsCorrection[4]) / 0.07f) + 1);
                for (int i = 0; i < nbBandes; i++)
                {
                    const float x = -1.1f + i * 0.22f;
                    t9Sol(x, x + 0.12f, 1.30f, 1.50f, blanc);
                }
            }

            // ROND-POINT lointain
            qC(500.f, 316.5f, 100.f, bord, 1.13f, 0.2f, 60);
            qC(500.f, 316.f, 100.f, asphalte, 1.04f, 0.17f, 60);
            for (int k = 0; k < 18; k++)
            {
                const float ang = k * 2.f * PI / 18.f;
                qC(500.f + 84.f * std::cos(ang), 316.f + 13.5f * std::sin(ang), 1.8f, blanc);
            }
            qC(500.f, 316.f, 100.f, bord, 0.55f, 0.1f, 48);
            qC(500.f, 315.f, 100.f, sf::Color(96, 170, 96), 0.5f, 0.085f, 48);
            for (int k = 0; k < 9; k++)
                qC(456.f + k * 11.5f, 315.f + 2.5f * std::sin(k * 1.7f), 2.2f,
                    (k % 3 == 0) ? sf::Color(240, 120, 150) : ((k % 3 == 1) ? sf::Color(250, 214, 80) : sf::Color(250, 250, 244)));
            qR(498.f, 287.f, 5.f, 28.f, sf::Color(112, 78, 52));
            qC(500.f, 282.f, 15.f, sf::Color(62, 150, 84));
            qC(490.f, 288.f, 10.f, sf::Color(76, 168, 96));
            qC(511.f, 288.f, 11.f, sf::Color(76, 168, 96));
            t9Voiture(432.f, 326.f, 24.f, 0.f, sf::Color(240, 196, 60), true, t, false);
            t9Voiture(572.f, 322.f, 22.f, 0.f, sf::Color(70, 150, 214), false, t, false);

            // brume de distance
            window.draw(t9Brume);

            // ================= 4. BATIMENTS (de loin vers pres) =================
            // fond de l'avenue (apres le rond-point)
            t9Immeuble(-1, 1.8f, 4.6f, 4.7f, 7.2f, 1.9f,
                sf::Color(234, 208, 164), sf::Color(212, 184, 140), sf::Color(180, 100, 72), false);
            t9Immeuble(1, 1.8f, 4.6f, 4.7f, 7.2f, 2.4f,
                sf::Color(202, 216, 232), sf::Color(172, 190, 210), sf::Color(96, 116, 150), false);
            // milieu : batiment JAUNE (gauche) et BOULANGERIE (droite)
            t9Immeuble(-1, 1.8f, 4.4f, 2.2f, 4.2f, 1.8f,
                sf::Color(248, 226, 170), sf::Color(226, 202, 150), sf::Color(196, 70, 62), false);
            t9Immeuble(1, 1.8f, 4.4f, 2.2f, 4.2f, 2.1f,
                sf::Color(238, 196, 170), sf::Color(214, 166, 146), sf::Color(120, 80, 70), true);
            // premier plan DROIT : grand immeuble qui encadre la scene
            // (l'immeuble GRIS du premier plan gauche a ete supprime)
            t9Immeuble(1, 1.8f, 3.5f, 1.0f, 1.6f, 3.2f,
                sf::Color(240, 214, 168), sf::Color(214, 188, 146), sf::Color(150, 86, 66), true);

            // ---- Batiment JAUNE : le DRAPEAU est plante sur son toit ----
            dessinerDrapeau(50.f, 44.f, t);

            // ---- Batiment JAUNE : porte, enfants derriere le muret ----
            qR(66.f, 284.f, 68.f, 148.f, sf::Color(250, 236, 200));           // porte
            qR(73.f, 290.f, 54.f, 142.f, sf::Color(52, 110, 170));
            qR(99.f, 290.f, 2.f, 142.f, sf::Color(30, 70, 120));
            qR(78.f, 300.f, 18.f, 26.f, sf::Color(150, 205, 235));
            qR(104.f, 300.f, 18.f, 26.f, sf::Color(150, 205, 235));
            qC(96.f, 366.f, 2.5f, OR);
            qC(104.f, 366.f, 2.5f, OR);
            qR(60.f, 428.f, 80.f, 6.f, sf::Color(196, 190, 178));
            // ---- DANGER 2 : enfants DERRIERE le muret de la cour ----
            // (ordre : d'abord les personnes, ensuite le muret par-dessus : on ne voit que le haut du corps)
            t9Pieton(84.f, 428.f, 0.8f, sf::Color(60, 110, 170), sf::Color(50, 52, 66), sf::Color(60, 40, 30), t, 4.f, false, false);
            t9Pieton(30.f, 428.f, 0.62f, sf::Color(240, 120, 60), sf::Color(50, 70, 130), sf::Color(40, 28, 24), t, 0.f, true, false);
            t9Pieton(50.f, 428.f, 0.56f, sf::Color(70, 180, 120), sf::Color(80, 80, 96), sf::Color(120, 80, 40), t, 1.f, true, false);
            t9Pieton(100.f, 428.f, 0.62f, sf::Color(250, 214, 70), sf::Color(60, 60, 110), sf::Color(30, 24, 22), t, 2.f, true, false);
            t9Pieton(118.f, 428.f, 0.58f, sf::Color(220, 90, 130), sf::Color(50, 70, 120), sf::Color(90, 60, 40), t, 3.f, true, false);
            t9Pieton(154.f, 428.f, 0.54f, sf::Color(120, 90, 200), sf::Color(60, 60, 80), sf::Color(50, 36, 30), t, 5.f, true, false);

            // muret de la cour (parties pleines a gauche et a droite)
            const sf::Color murCour(236, 216, 176);
            const sf::Color capCour(196, 70, 62);
            qR(0.f, 404.f, 62.f, 28.f, murCour);
            qR(138.f, 404.f, 34.f, 28.f, murCour);
            for (int k = 0; k < 3; k++)
            {
                qR(0.f, 412.f + k * 8.f, 62.f, 1.f, sf::Color(0, 0, 0, 30));
                qR(138.f, 412.f + k * 8.f, 34.f, 1.f, sf::Color(0, 0, 0, 30));
            }
            qR(0.f, 400.f, 62.f, 5.f, capCour);
            qR(138.f, 400.f, 34.f, 5.f, capCour);
            qR(0.f, 428.f, 172.f, 4.f, sf::Color(0, 0, 0, 40));
            // portail a barreaux (on voit les enfants a travers)
            for (int k = 0; k < 9; k++)
                qR(72.f + k * 7.f, 398.f, 2.f, 34.f, sf::Color(40, 46, 60));
            qR(70.f, 398.f, 60.f, 3.f, sf::Color(40, 46, 60));
            qR(70.f, 426.f, 60.f, 3.f, sf::Color(40, 46, 60));
            // piliers
            qR(58.f, 392.f, 14.f, 40.f, t9Teinte(murCour, 0.92f));
            qR(128.f, 392.f, 14.f, 40.f, t9Teinte(murCour, 0.92f));
            qR(56.f, 388.f, 18.f, 6.f, capCour);
            qR(126.f, 388.f, 18.f, 6.f, capCour);

            // petite haie le long du muret (sur la pelouse)
            for (int k = 0; k < 9; k++)
                qC(10.f + k * 19.f, 440.f, 11.f, (k % 2 == 0) ? sf::Color(76, 150, 84) : sf::Color(64, 138, 76), 1.f, 0.8f);

            // poteau de signalisation SANS panneau (danger enfants manquant)
            qC(156.f, 438.f, 11.f, sf::Color(0, 0, 0, 50), 1.f, 0.2f);
            qR(152.f, 292.f, 5.f, 146.f, sf::Color(150, 154, 164));
            qR(153.f, 292.f, 1.5f, 146.f, sf::Color(205, 208, 216));
            qR(149.f, 434.f, 11.f, 4.f, sf::Color(110, 114, 124));
            for (int k = 0; k < 2; k++)
            {
                qR(147.f, 300.f + k * 26.f, 15.f, 4.f, sf::Color(96, 100, 110));
                qC(149.f, 302.f + k * 26.f, 1.6f, sf::Color(220, 224, 230));
                qC(160.f, 302.f + k * 26.f, 1.6f, sf::Color(220, 224, 230));
            }
            qC(154.5f, 291.f, 3.f, sf::Color(120, 124, 134));

            // ---- DANGER CORRIGE (PANNEAUX) : panneau "attention enfants" fixe sur le poteau ----
            if (t9Corrige[1])
            {
                const sf::Color noirSigne(30, 30, 40);
                t9Poly({ { 154.5f, 282.f }, { 179.5f, 326.f }, { 129.5f, 326.f } }, sf::Color(214, 40, 44));
                t9Poly({ { 154.5f, 291.f }, { 172.f, 320.f }, { 137.f, 320.f } }, sf::Color(250, 250, 246));
                qC(150.f, 304.f, 2.4f, noirSigne);                         // grand enfant
                qR(148.f, 307.f, 4.f, 7.f, noirSigne);
                qR(148.4f, 314.f, 1.4f, 4.5f, noirSigne);
                qR(150.8f, 314.f, 1.4f, 4.5f, noirSigne);
                qC(159.f, 308.f, 1.9f, noirSigne);                         // petit enfant
                qR(157.2f, 310.5f, 3.6f, 5.f, noirSigne);
                qR(157.6f, 315.5f, 1.3f, 3.5f, noirSigne);
                qR(159.8f, 315.5f, 1.3f, 3.5f, noirSigne);
            }

            // ---- BOULANGERIE : enseigne, auvent, vitrine ----
            qR(836.f, 334.f, 164.f, 30.f, sf::Color(98, 58, 44));
            qR(836.f, 334.f, 164.f, 3.f, OR);
            qR(836.f, 361.f, 164.f, 3.f, OR);
            window.draw(t9TexteBoul);
            for (int i = 0; i < 8; i++)
            {
                const sf::Color c = (i % 2 == 0) ? sf::Color(214, 60, 52) : sf::Color(245, 238, 222);
                qR(834.f + i * 21.f, 366.f, 21.f, 18.f, c);
                qC(834.f + i * 21.f + 10.5f, 384.f, 10.5f, c, 1.f, 0.5f);
            }
            qR(840.f, 394.f, 112.f, 36.f, sf::Color(120, 80, 56));
            qR(844.f, 398.f, 104.f, 32.f, sf::Color(255, 232, 170));
            for (int i = 0; i < 6; i++)
                qC(858.f + i * 17.f, 422.f, 6.5f, sf::Color(200, 130, 56), 1.3f, 0.8f);
            qR(958.f, 380.f, 42.f, 52.f, sf::Color(120, 80, 56));
            qR(962.f, 384.f, 34.f, 48.f, sf::Color(150, 206, 236));
            qC(992.f, 410.f, 2.f, OR);

            // ================= 5. MOBILIER URBAIN, VEHICULES, PIETONS =================
            // arbres lointains + lampadaires lointains
            t9Arbre(615.f, 327.f, 0.5f, sf::Color(62, 150, 84));
            t9Arbre(326.f, 366.f, 0.8f, sf::Color(70, 160, 90));
            t9Lampadaire(391.f, 323.f, 0.45f);
            t9Lampadaire(609.f, 323.f, 0.45f);

            // panneau STOP (carrefour lointain, a gauche)
            qR(358.f, 322.f, 3.f, 28.f, sf::Color(150, 154, 164));
            {
                sf::CircleShape oct(13.f, 8);
                oct.setOrigin({ 13.f, 13.f });
                oct.setPosition({ 360.f, 314.f });
                oct.setRotation(sf::degrees(22.5f));
                oct.setFillColor(sf::Color(206, 36, 40));
                oct.setOutlineThickness(1.5f);
                oct.setOutlineColor(sf::Color(250, 250, 246));
                window.draw(oct);
                window.draw(t9TexteStop);
            }

            // panneau de vitesse "30" (devant le batiment jaune)
            qR(230.f, 372.f, 4.f, 52.f, sf::Color(150, 154, 164));
            qC(232.f, 360.f, 16.f, sf::Color(214, 40, 44));
            qC(232.f, 360.f, 12.f, sf::Color(250, 250, 246));
            window.draw(t9Texte30);

            // lampadaires moyens
            t9Lampadaire(276.f, 408.f, 0.95f);
            t9Lampadaire(720.f, 404.f, 0.95f);

            // circulation : voitures qui font la queue derriere l'accident
            t9Voiture(541.f, 319.f, 48.f, 0.f, sf::Color(200, 60, 60), false, t, false);
            t9Bus(425.f, 371.f, 97.f, sf::Color(250, 200, 40));            // bus scolaire (sens inverse)

            // ---- DANGER 4 : COLLISION entre deux voitures (voie de droite) ----
            qC(604.f, 410.f, 30.f, sf::Color(30, 30, 36, 110), 1.f, 0.16f);   // flaque d'huile
            t9Voiture(626.f, 394.f, 98.f, -20.f, sf::Color(52, 112, 204), true, t, true);
            t9Voiture(574.f, 405.f, 104.f, 11.f, sf::Color(212, 62, 54), false, t, true);
            for (int k = 0; k < 8; k++)                                       // debris et eclats de verre
            {
                const float x = 588.f + k * 9.5f + (k % 3) * 4.f;
                const float y = 410.f + static_cast<float>((k * 5) % 9);
                t9Poly({ { x, y }, { x + 6.f, y - 2.f }, { x + 3.f, y + 4.f } },
                    (k % 2 == 0) ? sf::Color(190, 225, 240, 230) : sf::Color(60, 60, 66));
            }
            for (int k = 0; k < 6; k++)                                       // fumee
            {
                const float p = std::fmod(t * 0.28f + k / 6.f, 1.f);
                qC(596.f + 14.f * std::sin(p * 5.f + k) + p * 18.f, 326.f - p * 84.f, 7.f + p * 20.f,
                    sf::Color(110, 110, 116, alpha(170.f * (1.f - p))));
            }
            for (int k = 0; k < 5; k++)                                       // etincelles
            {
                const float f = std::fabs(std::sin(t * 9.f + k * 1.9f));
                if (f > 0.55f)
                    qC(594.f + 12.f * std::cos(k * 1.3f + t * 3.f), 334.f + 9.f * std::sin(k * 2.1f + t * 4.f),
                        1.6f + f, sf::Color(255, 210, 70, alpha(255.f * f)));
            }

            // ---- DANGER CORRIGE (BARRIERES) : barrieres de securite autour de l'accident ----
            if (t9Corrige[2])
            {
                auto barriere = [&](float cx, float by, float sb, bool feuFlash)
                    {
                        qC(cx, by + 1.f * sb, 21.f * sb, sf::Color(0, 0, 0, 50), 1.f, 0.18f);
                        qR(cx - 14.f * sb, by - 14.f * sb, 3.f * sb, 14.f * sb, sf::Color(90, 92, 104));
                        qR(cx + 11.f * sb, by - 14.f * sb, 3.f * sb, 14.f * sb, sf::Color(90, 92, 104));
                        qR(cx - 17.f * sb, by - 26.f * sb, 34.f * sb, 11.f * sb, sf::Color(250, 250, 246));
                        for (int k = 0; k < 4; k++)
                            qR(cx - 17.f * sb + k * 9.f * sb, by - 26.f * sb, 4.5f * sb, 11.f * sb, sf::Color(220, 50, 46));
                        if (feuFlash && std::sin(t * 7.f) > 0.f)                        // feu orange clignotant
                        {
                            qC(cx, by - 30.f * sb, 8.f * sb, sf::Color(255, 160, 30, 110));
                            qC(cx, by - 30.f * sb, 3.f * sb, sf::Color(255, 210, 70));
                        }
                    };
                barriere(506.f, 424.f, 1.1f, true);      // cote gauche
                barriere(696.f, 416.f, 1.1f, true);      // cote droit
                barriere(552.f, 438.f, 1.3f, false);     // devant l'accident
                barriere(598.f, 438.f, 1.3f, false);
                barriere(644.f, 438.f, 1.3f, false);
            }

            // curieux qui regardent l'accident
            t9Pieton(742.f, 406.f, 0.5f, sf::Color(70, 130, 190), sf::Color(50, 56, 80), sf::Color(40, 30, 28), t, 0.f, false, false);
            t9Pieton(760.f, 408.f, 0.46f, sf::Color(230, 190, 70), sf::Color(80, 70, 66), sf::Color(120, 80, 50), t, 1.f, false, false);
            t9Pieton(700.f, 383.f, 0.5f, sf::Color(190, 80, 120), sf::Color(60, 60, 70), sf::Color(30, 24, 22), t, 2.f, false, true);

            // voiture qui traverse sur la rue transversale (profil, coupee par le bord droit)
            t9VoitureCote(944.f, 472.f, 150.f, sf::Color(70, 150, 90));

            // ---- DANGER 5 : MOTARD SANS CASQUE (traverse le carrefour) ----
            t9Moto(330.f, 492.f, 1.15f, t);

            // ---- DANGER 1 : FEUX DE CIRCULATION (mat a bras, coin droit du carrefour) ----
            qC(868.f, 504.f, 24.f, sf::Color(0, 0, 0, 55), 1.f, 0.2f);
            qR(856.f, 494.f, 24.f, 10.f, sf::Color(66, 72, 84));
            t9Quad(sf::Vector2f(862.f, 496.f), sf::Vector2f(874.f, 496.f),
                sf::Vector2f(871.f, 188.f), sf::Vector2f(865.f, 188.f), sf::Color(86, 92, 106));
            t9Quad(sf::Vector2f(862.f, 496.f), sf::Vector2f(866.f, 496.f),
                sf::Vector2f(866.f, 188.f), sf::Vector2f(865.f, 188.f), sf::Color(132, 138, 152));
            t9Quad(sf::Vector2f(871.f, 184.f), sf::Vector2f(871.f, 196.f),
                sf::Vector2f(640.f, 206.f), sf::Vector2f(640.f, 199.f), sf::Color(86, 92, 106));
            t9Seg(sf::Vector2f(868.f, 250.f), sf::Vector2f(826.f, 196.f), 5.f, sf::Color(76, 82, 96));
            qC(868.f, 186.f, 6.f, sf::Color(96, 102, 116));

            // feu en bon etat (feu vert allume)
            qR(796.f, 198.f, 8.f, 6.f, sf::Color(70, 76, 88));
            qR(779.f, 201.f, 42.f, 104.f, sf::Color(255, 196, 40));
            qR(783.f, 205.f, 34.f, 96.f, sf::Color(34, 38, 46));
            qC(800.f, 224.f, 10.f, sf::Color(96, 34, 34));
            qC(800.f, 253.f, 10.f, sf::Color(104, 84, 26));
            {
                const float pulse = 0.5f + 0.5f * std::sin(t * 3.f);
                qC(800.f, 282.f, 26.f, sf::Color(70, 240, 130, alpha(40.f + 40.f * pulse)));
                qC(800.f, 282.f, 10.f, sf::Color(80, 240, 130));
                qC(797.f, 279.f, 3.f, sf::Color(220, 255, 230));
            }

            // feu CASSE : pend de travers, vitres fissurees, lampes eteintes, fils qui crachent des etincelles
            if (!t9Corrige[3])
            {
                const sf::Vector2f A(700.f, 203.f);
                const float ang = (24.f + 3.f * std::sin(t * 2.2f)) * PI / 180.f;
                const float ca = std::cos(ang);
                const float sa = std::sin(ang);
                auto rp = [&](float x, float y) -> sf::Vector2f
                    {
                        return sf::Vector2f(A.x + x * ca - y * sa, A.y + x * sa + y * ca);
                    };

                qR(694.f, 199.f, 12.f, 6.f, sf::Color(70, 76, 88));                  // bride restee sur le bras
                t9Seg(sf::Vector2f(700.f, 205.f), rp(-8.f, -2.f), 2.f, sf::Color(30, 30, 34));
                t9Quad(rp(-22.f, -2.f), rp(22.f, -2.f), rp(22.f, 104.f), rp(-22.f, 104.f),
                    sf::Color(214, 168, 36));
                t9Quad(rp(-18.f, 2.f), rp(18.f, 2.f), rp(18.f, 100.f), rp(-18.f, 100.f),
                    sf::Color(34, 38, 46));

                const float flick = std::sin(t * 13.f) + std::sin(t * 7.3f);
                const sf::Vector2f l1 = rp(0.f, 24.f);
                const sf::Vector2f l2 = rp(0.f, 52.f);
                const sf::Vector2f l3 = rp(0.f, 80.f);
                if (flick > 1.1f)
                {
                    qC(l1.x, l1.y, 20.f, sf::Color(255, 70, 60, 70));
                    qC(l1.x, l1.y, 10.f, sf::Color(255, 90, 80));
                }
                else
                    qC(l1.x, l1.y, 10.f, sf::Color(70, 28, 28));
                qC(l2.x, l2.y, 10.f, sf::Color(62, 52, 24));
                qC(l3.x, l3.y, 10.f, sf::Color(12, 12, 14));                          // lampe arrachee
                qRing(l3.x, l3.y, 10.f, 2.f, sf::Color(70, 72, 80));

                t9Seg(rp(-12.f, 14.f), rp(-2.f, 36.f), 1.5f, sf::Color(240, 240, 240, 210));   // fissures
                t9Seg(rp(-2.f, 36.f), rp(11.f, 31.f), 1.2f, sf::Color(240, 240, 240, 210));
                t9Seg(rp(-9.f, 46.f), rp(7.f, 62.f), 1.5f, sf::Color(240, 240, 240, 190));
                t9Seg(rp(7.f, 62.f), rp(-4.f, 70.f), 1.2f, sf::Color(240, 240, 240, 190));

                // fils qui pendent et etincelles
                const sf::Vector2f c0 = rp(6.f, 104.f);
                const sf::Vector2f c1 = c0 + sf::Vector2f(-14.f + 6.f * std::sin(t * 2.f), 34.f);
                const sf::Vector2f c2 = c1 + sf::Vector2f(6.f + 5.f * std::sin(t * 2.6f), 26.f);
                t9Seg(c0, c1, 2.f, sf::Color(30, 30, 34));
                t9Seg(c1, c2, 2.f, sf::Color(30, 30, 34));
                t9Seg(rp(0.f, 98.f), c1 + sf::Vector2f(10.f, 8.f), 1.5f, sf::Color(210, 60, 50));
                for (int k = 0; k < 6; k++)
                {
                    const float f = std::fabs(std::sin(t * 11.f + k * 1.7f));
                    if (f > 0.5f)
                        qC(c2.x + 9.f * std::cos(k * 1.9f + t * 5.f), c2.y + 8.f * std::sin(k * 2.3f + t * 6.f),
                            1.4f + 1.6f * f, sf::Color(255, 214, 80, alpha(255.f * f)));
                }
                if (flick > 1.4f)
                    qC(l3.x, l3.y, 4.f, sf::Color(255, 240, 160, 220));
            }
            else
            {
                // DANGER CORRIGE (PIECES FEU) : feu redresse, meme modele que le feu en bon etat,
                // mais il fonctionne : vert -> orange -> rouge en boucle
                qR(696.f, 198.f, 8.f, 6.f, sf::Color(70, 76, 88));
                qR(679.f, 201.f, 42.f, 104.f, sf::Color(255, 196, 40));
                qR(683.f, 205.f, 34.f, 96.f, sf::Color(34, 38, 46));
                const float cycle = std::fmod(t, 6.f);
                const bool rouge = cycle >= 4.f;
                const bool orange = cycle >= 3.f && cycle < 4.f;
                const bool vert = cycle < 3.f;
                qC(700.f, 224.f, 10.f, rouge ? sf::Color(255, 70, 60) : sf::Color(96, 34, 34));
                qC(700.f, 253.f, 10.f, orange ? sf::Color(255, 200, 60) : sf::Color(104, 84, 26));
                qC(700.f, 282.f, 10.f, vert ? sf::Color(80, 240, 130) : sf::Color(30, 80, 50));
                if (rouge)
                    qC(700.f, 224.f, 26.f, sf::Color(255, 70, 60, 60));
                if (orange)
                    qC(700.f, 253.f, 26.f, sf::Color(255, 200, 60, 60));
                if (vert)
                    qC(700.f, 282.f, 26.f, sf::Color(70, 240, 130, 60));
                qC(697.f, vert ? 279.f : (orange ? 250.f : 221.f), 3.f, sf::Color(240, 255, 245, 200));   // reflet
            }

            // ---- DANGER 3 : zone sans passage pieton - pietons qui attendent sur les trottoirs ----
            t9Pieton(86.f, 536.f, 1.1f, sf::Color(80, 140, 200), sf::Color(50, 54, 80), sf::Color(40, 30, 28), t, 0.f, false, false);
            t9Pieton(48.f, 544.f, 1.0f, sf::Color(220, 120, 80), sf::Color(70, 66, 80), sf::Color(110, 70, 40), t, 1.f, false, false);
            t9Pieton(906.f, 534.f, 1.1f, sf::Color(230, 190, 70), sf::Color(60, 70, 100), sf::Color(30, 24, 22), t, 2.f, false, false);
            t9Pieton(950.f, 544.f, 1.0f, sf::Color(190, 90, 140), sf::Color(50, 52, 66), sf::Color(80, 50, 36), t, 3.f, true, false);

            // ---- Effet de reparation : onde qui s'elargit 0,9 s autour du danger qui vient d'etre corrige ----
            {
                // x, y, aplatissement vertical, rayon max
                const float eclat[5][4] = {
                    { 316.f, 365.f, 1.f, 42.f },     // casque (tete du motard)
                    { 154.f, 304.f, 1.f, 46.f },     // panneau
                    { 600.f, 380.f, 0.6f, 100.f },   // accident
                    { 700.f, 250.f, 1.f, 58.f },     // feu
                    { 500.f, 537.f, 0.25f, 150.f }   // passage pieton
                };
                for (int i = 0; i < 5; i++)
                {
                    const float dt = t - t9TempsCorrection[i];
                    if (!t9Corrige[i] || dt < 0.f || dt > 0.9f)
                        continue;
                    const float p = dt / 0.9f;
                    qRing(eclat[i][0], eclat[i][1], 10.f + eclat[i][3] * p, 3.f,
                        sf::Color(255, 230, 120, alpha(230.f * (1.f - p))), 1.f, eclat[i][2]);
                }
            }

            // ================= 6. AMBIANCE =================
            window.draw(t9OmbreHaut);
            window.draw(t9OmbreBas);
            window.draw(vigGauche);
            window.draw(vigDroite);

            // ================= 7. HUD (haut) =================
            window.draw(t9HudOmbre);
            window.draw(t9HudFond);
            window.draw(t9HudBarre);
            qR(143.f, 14.f, 18.f, 44.f, sf::Color(26, 30, 38));                // mini feu tricolore
            qC(152.f, 24.f, 5.f, sf::Color(230, 60, 56));
            qC(152.f, 36.f, 5.f, sf::Color(250, 190, 50, 90));
            qC(152.f, 48.f, 5.f, sf::Color(70, 220, 120, 90));
            window.draw(t9HudTitre);
            window.draw(t9HudObjectif);
            window.draw(t9HudScore);
            window.draw(t9HudDangers);
            window.draw(t9HudProgressFond);
            window.draw(t9HudProgress);
            for (int k = 1; k < 5; k++)
                qR(142.f + 716.f * k / 5.f - 1.f, 60.f, 2.f, 12.f, sf::Color(240, 200, 90, 170));

            // espace pour les futurs messages
            qR(284.f, 92.f, 460.f, 30.f, sf::Color(0, 0, 0, 70));
            qR(280.f, 88.f, 460.f, 30.f, sf::Color(14, 28, 60, 228));
            qR(280.f, 88.f, 460.f, 2.f, sf::Color(240, 200, 90));
            qR(280.f, 116.f, 460.f, 2.f, sf::Color(240, 200, 90));
            qR(280.f, 88.f, 5.f, 30.f, sf::Color(255, 140, 40));
            qP({ { 304.f, 93.f }, { 316.f, 113.f }, { 292.f, 113.f } }, sf::Color(255, 190, 50));
            qR(302.8f, 100.f, 2.5f, 7.f, sf::Color(30, 30, 40));
            qC(304.f, 110.f, 1.5f, sf::Color(30, 30, 40));
            window.draw(t9Message);

            // ================= 8. BARRE D'EQUIPEMENTS (bas) =================
            qR(34.f, 588.f, 936.f, 56.f, sf::Color(0, 0, 0, 70));
            qR(30.f, 584.f, 936.f, 56.f, sf::Color(14, 28, 60, 238));
            qR(30.f, 584.f, 936.f, 2.f, sf::Color(240, 200, 90));
            qR(30.f, 638.f, 936.f, 2.f, sf::Color(240, 200, 90));
            qR(30.f, 584.f, 8.f, 56.f, sf::Color(255, 140, 40));
            window.draw(t9EquipTitre);

            for (int i = 0; i < 5; i++)
            {
                const float x0 = 186.f + i * 156.f;
                qR(x0, 590.f, 148.f, 44.f, sf::Color(22, 40, 78));
                qR(x0, 590.f, 148.f, 2.f, sf::Color(240, 200, 90, 150));
                qR(x0, 632.f, 148.f, 2.f, sf::Color(240, 200, 90, 150));
                qR(x0, 590.f, 2.f, 44.f, sf::Color(240, 200, 90, 150));
                qR(x0 + 146.f, 590.f, 2.f, 44.f, sf::Color(240, 200, 90, 150));
                qR(x0 + 2.f, 592.f, 144.f, 10.f, sf::Color(255, 255, 255, 14));
                window.draw(t9Etiquettes[static_cast<std::size_t>(i)]);

                const float cx = x0 + 26.f;
                const float cy = 612.f;
                if (i == 0)                                                      // casque
                {
                    qC(cx, cy, 13.f, sf::Color(236, 72, 52));
                    qR(cx - 13.f, cy, 26.f, 9.f, sf::Color(236, 72, 52));
                    qR(cx - 3.f, cy - 4.f, 16.f, 7.f, sf::Color(40, 50, 70));
                    qR(cx - 1.f, cy - 13.f, 3.f, 9.f, sf::Color::White);
                    qC(cx - 6.f, cy - 6.f, 3.f, sf::Color(255, 255, 255, 140));
                }
                else if (i == 1)                                                 // panneaux
                {
                    qC(cx + 12.f, cy + 6.f, 8.f, sf::Color(40, 100, 190));
                    qC(cx + 12.f, cy + 6.f, 5.f, sf::Color(250, 250, 246));
                    qP({ { cx - 2.f, cy - 15.f }, { cx + 13.f, cy + 11.f }, { cx - 17.f, cy + 11.f } },
                        sf::Color(214, 40, 44));
                    qP({ { cx - 2.f, cy - 9.f }, { cx + 8.f, cy + 8.f }, { cx - 12.f, cy + 8.f } },
                        sf::Color(250, 250, 246));
                    qR(cx - 3.5f, cy - 3.f, 3.f, 7.f, sf::Color(30, 30, 40));
                    qC(cx - 2.f, cy + 6.f, 1.5f, sf::Color(30, 30, 40));
                }
                else if (i == 2)                                                 // barrieres
                {
                    qR(cx - 14.f, cy + 2.f, 3.f, 13.f, sf::Color(90, 92, 104));
                    qR(cx + 11.f, cy + 2.f, 3.f, 13.f, sf::Color(90, 92, 104));
                    qR(cx - 17.f, cy - 8.f, 34.f, 11.f, sf::Color(250, 250, 246));
                    for (int k = 0; k < 4; k++)
                        qR(cx - 17.f + k * 9.f, cy - 8.f, 4.5f, 11.f, sf::Color(220, 50, 46));
                }
                else if (i == 3)                                                 // pieces de feu
                {
                    qR(cx - 8.f, cy - 16.f, 16.f, 32.f, sf::Color(34, 38, 48));
                    qC(cx, cy - 9.f, 4.f, sf::Color(230, 60, 56));
                    qC(cx, cy, 4.f, sf::Color(250, 190, 50));
                    qC(cx, cy + 9.f, 4.f, sf::Color(70, 220, 120));
                    t9Seg(sf::Vector2f(cx + 12.f, cy + 14.f), sf::Vector2f(cx + 20.f, cy + 4.f), 3.f, sf::Color(200, 205, 212));
                }
                else                                                             // marquage routier
                {
                    qR(cx - 16.f, cy - 13.f, 32.f, 26.f, sf::Color(70, 74, 86));
                    qR(cx - 2.f, cy - 11.f, 4.f, 8.f, sf::Color(250, 250, 246));
                    qR(cx - 2.f, cy + 3.f, 4.f, 8.f, sf::Color(250, 250, 246));
                    qR(cx - 14.f, cy - 13.f, 3.f, 26.f, sf::Color(250, 250, 246, 200));
                }

                // equipement SELECTIONNE : contour dore discret qui pulse doucement
                if (i == t9EquipChoisi)
                {
                    const sf::Color halo(255, 236, 140, alpha(200.f + 55.f * std::sin(t * 6.f)));
                    qR(x0, 590.f, 148.f, 44.f, sf::Color(255, 236, 140, 26));
                    qR(x0 - 3.f, 587.f, 154.f, 3.f, halo);
                    qR(x0 - 3.f, 634.f, 154.f, 3.f, halo);
                    qR(x0 - 3.f, 587.f, 3.f, 50.f, halo);
                    qR(x0 + 148.f, 587.f, 3.f, 50.f, halo);
                }

                // equipement deja utilise (son danger est corrige) : petite coche verte dans le coin
                if (t9Corrige[i])
                {
                    qC(x0 + 140.f, 598.f, 5.5f, sf::Color(60, 190, 110));
                    t9Seg(sf::Vector2f(x0 + 137.f, 598.f), sf::Vector2f(x0 + 139.5f, 601.f), 1.8f, sf::Color::White);
                    t9Seg(sf::Vector2f(x0 + 139.5f, 601.f), sf::Vector2f(x0 + 144.f, 595.f), 1.8f, sf::Color::White);
                }
            }
        };

    // ========================================================================
    // TRI9 SALAMA : GAMEPLAY (messages, ecran de victoire, hitboxes, fonctions)
    // ========================================================================
    const char* const t9MessageDepart = "OBSERVE BIEN LA RUE : 5 DANGERS T'ATTENDENT !";
    const char* const t9MessagesSucces[5] = {
        "BRAVO ! LE MOTARD A MAINTENANT UN CASQUE !",
        "BRAVO ! PANNEAU POSE PRES DE L'ECOLE !",
        "BRAVO ! ACCIDENT SECURISE PAR DES BARRIERES !",
        "BRAVO ! LE FEU DE CIRCULATION EST REPARE !",
        "BRAVO ! PASSAGE PIETON TRACE !" };

    std::string t9MessageTexte;          // message temporaire (reussite ou erreur)
    float t9MessageFin = 0.f;            // instant (horlogeMenu) ou il disparait
    int t9MessageType = 0;               // 1 = reussite (vert), 2 = erreur (orange)

    // ---- Ecran de victoire (panneau au centre, meme emplacement que NQIYA / QATRA) ----
    sf::RectangleShape t9VictoireOmbre({ 640.f, 250.f });
    t9VictoireOmbre.setPosition({ 184.f, 234.f });
    t9VictoireOmbre.setFillColor(sf::Color(0, 0, 0, 70));

    sf::RectangleShape t9VictoireFond({ 640.f, 250.f });
    t9VictoireFond.setPosition({ 180.f, 230.f });
    t9VictoireFond.setFillColor(sf::Color(18, 34, 66, 240));
    t9VictoireFond.setOutlineThickness(3.f);
    t9VictoireFond.setOutlineColor(sf::Color(240, 200, 90));

    sf::RectangleShape t9VictoireBarre({ 10.f, 250.f });
    t9VictoireBarre.setPosition({ 180.f, 230.f });
    t9VictoireBarre.setFillColor(sf::Color(255, 140, 40));

    sf::Text t9VictoireTitre(font, "ROUTE SECURISEE !", 34);
    t9VictoireTitre.setStyle(sf::Text::Bold);
    t9VictoireTitre.setFillColor(sf::Color(255, 215, 90));
    t9VictoireTitre.setOutlineThickness(2.f);
    t9VictoireTitre.setOutlineColor(sf::Color(150, 80, 20));
    centrerTexte(t9VictoireTitre, { 505.f, 280.f });

    sf::Text t9VictoireScore(font, "", 22);       // rempli au moment de la victoire
    t9VictoireScore.setFillColor(sf::Color::White);

    sf::Text t9VictoireTemps(font, "", 20);       // rempli au moment de la victoire
    t9VictoireTemps.setFillColor(sf::Color(240, 215, 130));

    // ---- Hitboxes : calculees a partir des positions dessinees dans dessinerTri9 ----
    // Barre d'equipements : x0 = 186 + i * 156, y = 590, 148 x 44 (comme dans le dessin)
    auto t9ZoneEquip = [](int i) -> sf::FloatRect
        {
            return sf::FloatRect({ 186.f + i * 156.f, 590.f }, { 148.f, 44.f });
        };

    // Dangers 0 a 3 : rectangles ecran. Le danger 4 (marquage) est teste en perspective (voir plus bas).
    const std::vector<sf::FloatRect> t9ZonesDanger[5] = {
        // 0 CASQUE : motard + moto  t9Moto(330, 492, 1.15) -> roues a +-57 px, tete jusqu'a -126 px, sol a 492
        { sf::FloatRect({ 264.f, 346.f }, { 132.f, 148.f }) },
        // 1 PANNEAUX : le panneau a poser (129..180 x 282..326) + le poteau (x 147..162, y 291..438)
        { sf::FloatRect({ 128.f, 280.f }, { 54.f, 48.f }), sf::FloatRect({ 145.f, 288.f }, { 20.f, 152.f }) },
        // 2 BARRIERES : voiture bleue (626,394), voiture rouge (574,405) et debris au sol
        { sf::FloatRect({ 562.f, 312.f }, { 114.f, 102.f }), sf::FloatRect({ 519.f, 320.f }, { 117.f, 98.f }),
          sf::FloatRect({ 586.f, 408.f }, { 84.f, 14.f }) },
          // 3 PIECES FEU : feu casse accroche en (700,203) (balancement compris) + fils qui pendent
          { sf::FloatRect({ 632.f, 189.f }, { 92.f, 121.f }), sf::FloatRect({ 628.f, 298.f }, { 46.f, 76.f }) },
          // 4 MARQUAGE : pas de rectangle (zone au sol)
          {}
    };

    // Le point p (ecran) touche-t-il le danger i ?
    auto t9SurDanger = [&](int i, sf::Vector2f p) -> bool
        {
            if (i == 4)
            {
                // Zone au sol sans passage pieton : on inverse la projection de t9P
                // (X lateral, Z profondeur) : X -1.5..1.5, Z 1.30..1.52 (comme les bateaux de trottoir jaunes)
                if (p.y <= T9_HORIZON + 1.f)
                    return false;
                const float Z = T9_ECHELLE / (p.y - T9_HORIZON);
                const float X = (p.x - 500.f) * Z / T9_ECHELLE;
                return Z >= 1.30f && Z <= 1.52f && X >= -1.5f && X <= 1.5f;
            }
            for (const sf::FloatRect& z : t9ZonesDanger[i])
                if (z.contains(p))
                    return true;
            return false;
        };

    // Message temporaire dans le bandeau (2,6 s) : type 1 = reussite, 2 = erreur
    auto t9Annoncer = [&](const std::string& texte, int type)
        {
            t9MessageTexte = texte;
            t9MessageType = type;
            t9MessageFin = horlogeMenu.getElapsedTime().asSeconds() + 2.6f;
        };

    // Remet TRI9 SALAMA a zero (appelee a chaque entree dans le stage)
    auto reinitialiserTri9 = [&]()
        {
            chronoStage.restart();
            t9EquipChoisi = -1;
            for (int i = 0; i < 5; i++)
            {
                t9Corrige[i] = false;
                t9TempsCorrection[i] = 0.f;
            }
            t9Score = 0;
            t9NbCorriges = 0;
            t9Termine = false;
            t9TempsFin = 0.f;
            t9MessageTexte.clear();
            t9MessageFin = 0.f;
            t9MessageType = 0;
        };

    // Clic sur le danger i avec l'equipement en main
    auto t9ClicDanger = [&](int i)
        {
            if (t9Corrige[i])
            {
                t9Annoncer("CE DANGER EST DEJA CORRIGE !", 2);   // ni points ni changement
                return;
            }
            if (t9EquipChoisi < 0)
            {
                t9Annoncer("CHOISIS D'ABORD UN EQUIPEMENT EN BAS !", 2);
                return;
            }
            if (t9EquipChoisi != i)
            {
                t9Annoncer("CE N'EST PAS LE BON EQUIPEMENT !", 2);   // l'equipement reste en main
                return;
            }

            // BON EQUIPEMENT : danger corrige, +100 points, une seule fois
            const float now = horlogeMenu.getElapsedTime().asSeconds();
            t9Corrige[i] = true;
            t9TempsCorrection[i] = now;
            t9Score += 100;
            t9NbCorriges++;
            t9EquipChoisi = -1;
            t9Annoncer(t9MessagesSucces[i], 1);
            std::cout << "TRI9 : danger " << t9NomsEquip[i] << " corrige ("
                << t9NbCorriges << "/5, score " << t9Score << ")" << std::endl;

            // VICTOIRE : les 5 dangers sont corriges
            if (t9NbCorriges >= 5)
            {
                t9Termine = true;
                t9TempsFin = now;
                const int secondes = static_cast<int>(chronoStage.getElapsedTime().asSeconds());
                t9VictoireScore.setString("SCORE FINAL : " + std::to_string(t9Score) + " POINTS");
                t9VictoireTemps.setString("DANGERS : " + std::to_string(t9NbCorriges) + " / 5   -   TEMPS : "
                    + std::to_string(secondes / 60) + " MIN " + std::to_string(secondes % 60) + " S");
                centrerTexte(t9VictoireScore, { 505.f, 335.f });
                centrerTexte(t9VictoireTemps, { 505.f, 375.f });
            }
        };

    // Le panneau de victoire apparait 1,6 s apres la derniere correction (on voit la reparation)
    auto t9PanneauVisible = [&]() -> bool
        {
            return t9Termine && horlogeMenu.getElapsedTime().asSeconds() - t9TempsFin >= 1.6f;
        };

    // Met a jour le HUD (score, compteur, barre, message) : appelee a chaque image dans TRI9
    auto t9MettreAJourHud = [&](float tNow)
        {
            t9HudScore.setString("SCORE : " + std::to_string(t9Score));
            {
                sf::FloatRect b = t9HudScore.getLocalBounds();
                t9HudScore.setOrigin({ b.position.x + b.size.x, 0.f });
            }
            t9HudDangers.setString("DANGERS : " + std::to_string(t9NbCorriges) + " / 5");
            {
                sf::FloatRect b = t9HudDangers.getLocalBounds();
                t9HudDangers.setOrigin({ b.position.x + b.size.x, 0.f });
            }
            t9HudProgress.setSize({ 716.f * static_cast<float>(t9NbCorriges) / 5.f, 8.f });

            if (tNow < t9MessageFin)
            {
                t9Message.setString(t9MessageTexte);
                t9Message.setFillColor(t9MessageType == 1 ? sf::Color(170, 255, 190) : sf::Color(255, 190, 140));
            }
            else if (t9Termine)
            {
                t9Message.setString("TOUS LES DANGERS SONT CORRIGES !");
                t9Message.setFillColor(sf::Color(170, 255, 190));
            }
            else if (t9EquipChoisi >= 0)
            {
                t9Message.setString(std::string(t9NomsEquip[t9EquipChoisi]) + " CHOISI : CLIQUE SUR LE DANGER !");
                t9Message.setFillColor(sf::Color(255, 236, 140));
            }
            else
            {
                t9Message.setString(t9MessageDepart);
                t9Message.setFillColor(sf::Color::White);
            }
            centrerTexte(t9Message, { 514.f, 103.f });
        };

    // ========================================================================
    // DAW : SECURITE DOMESTIQUE ET ECONOMIES D'ENERGIE (salon marocain)
    // ========================================================================
    // Un seul salon, 9 situations. Toute la logique de DAW est dans ce bloc :
    // elle n'utilise aucune variable des autres stages (seulement les outils
    // communs : window, font, horlogeMenu, qR / qC / qP / qZel / qRing, centrerTexte).
    constexpr int DAW_NB = 9;                 // nombre de situations
    const float DAW_PI = 3.14159265f;

    // ---- Etat du stage (tout est remis a zero par reinitialiserDaw) ----
    bool dawActif = false;                    // true tant qu'on est dans DAW (sert a la remise a zero)
    bool dawResolue[DAW_NB] = {};             // situation deja validee ?
    int dawNbResolues = 0;
    int dawScore = 0;
    bool dawTermine = false;
    float dawTempsFin = 0.f;
    float dawDebut = 0.f;                     // instant (horlogeMenu) du debut de la partie
    float dawBarre = 0.f;                     // progression affichee (rattrape doucement la vraie)
    int dawSel = -1;                          // situation selectionnee (-1 = aucune)
    int dawSelElem = 0;                       // zone choisie dans la situation (lampe 0/1, clim 0 / fenetre 1)

    int dawFerEtape = 0;                      // 0 = pose a plat, 1 = sur son support, 2 = debranche
    float dawFerT1 = -100.f, dawFerT2 = -100.f;
    bool dawTvAllumee = true;
    float dawTvT = -100.f;
    bool dawLampeAllumee[2] = { true, true };
    float dawLampeT[2] = { -100.f, -100.f };
    bool dawDetecteur = false;
    float dawDetecteurT = -100.f;
    int dawClim = 0;                          // 0 = clim + fenetre ouverte, 1 = fenetre fermee, 2 = clim arretee
    float dawClimT = -100.f;
    bool dawPriseSignalee = false;
    float dawPriseT = -100.f;
    bool dawCableSecurise = false;
    float dawCableT = -100.f;
    bool dawChargeurDebranche = false;
    float dawChargeurT = -100.f;
    bool dawTableLiberee = false;
    float dawTableT = -100.f;

    std::wstring dawMsgTexte;                 // message temporaire (bandeau du bas)
    float dawMsgFin = 0.f;
    int dawMsgType = 0;                       // 1 = reussite (bleu), 2 = erreur (orange), 3 = alerte (rouge)

    std::vector<DawFlottant> dawFlottants;

    // ---- Textes (accents en \u pour rester independants de l'encodage du fichier) ----
    const wchar_t* const dawNomObjet[DAW_NB] = {
        L"FER \u00C0 REPASSER", L"T\u00C9L\u00C9VISION", L"LAMPE", L"PLAFOND", L"CLIMATISATION",
        L"PRISE MURALE", L"C\u00C2BLE \u00C9LECTRIQUE", L"CHARGEUR", L"TABLE BASSE" };

    const wchar_t* const dawDescription[DAW_NB] = {
        L"Ce fer est pos\u00E9 \u00E0 plat, encore\nbranch\u00E9 et allum\u00E9. Aucun v\u00EAtement\nn'est dessous. Que faire ?",
        L"La t\u00E9l\u00E9vision est allum\u00E9e mais\npersonne ne la regarde.",
        L"Le soleil entre d\u00E9j\u00E0 par la fen\u00EAtre,\nmais cette lampe reste allum\u00E9e.",
        L"Il n'y a aucun d\u00E9tecteur de fum\u00E9e\nau plafond de ce salon.",
        L"La clim fonctionne alors que la\nfen\u00EAtre est grande ouverte.",
        L"Cette prise est fissur\u00E9e et br\u00FBl\u00E9e :\nelle est dangereuse.",
        L"L'isolant de ce c\u00E2ble est arrach\u00E9 :\nles fils sont \u00E0 nu.",
        L"Ce chargeur est branch\u00E9, mais\naucun t\u00E9l\u00E9phone n'est connect\u00E9.",
        L"Le pied de la table \u00E9crase\nun c\u00E2ble \u00E9lectrique." };

    // Messages affiches quand on selectionne un objet
    const wchar_t* const dawAlerte[DAW_NB] = {
        L"Attention ! Ce fer est encore allum\u00E9.",
        L"Attention ! La t\u00E9l\u00E9vision tourne pour rien.",
        L"Il fait jour : cette lampe est inutile.",
        L"Attention ! Aucun d\u00E9tecteur de fum\u00E9e ici.",
        L"Gaspillage ! La clim tourne fen\u00EAtre ouverte.",
        L"Danger \u00E9lectrique d\u00E9tect\u00E9 !",
        L"Danger \u00E9lectrique d\u00E9tect\u00E9 !",
        L"Ce chargeur consomme sans t\u00E9l\u00E9phone.",
        L"Ce c\u00E2ble est \u00E9cras\u00E9 par un pied de meuble." };

    // 3 actions par objet (la bonne n'est pas toujours au meme rang)
    // code : 0 = mauvaise action, 1 = bonne action (A), 2 = bonne action (B)
    const wchar_t* const dawLibelle[DAW_NB][3] = {
        { L"Laisser le fer chauffer", L"Placer sur le support", L"D\u00E9brancher" },
        { L"Augmenter le volume", L"Changer de cha\u00EEne", L"\u00C9teindre la t\u00E9l\u00E9vision" },
        { L"\u00C9teindre la lumi\u00E8re", L"Changer l'ampoule", L"Laisser allum\u00E9e" },
        { L"Accrocher un tableau", L"Installer un d\u00E9tecteur", L"Ne rien faire" },
        { L"Baisser la temp\u00E9rature", L"Fermer la fen\u00EAtre", L"Arr\u00EAter la climatisation" },
        { L"Brancher un appareil", L"Laisser comme \u00E7a", L"R\u00E9parer la prise" },
        { L"R\u00E9parer le c\u00E2ble", L"Toucher le c\u00E2ble", L"Envelopper de scotch" },
        { L"Brancher un t\u00E9l\u00E9phone", L"D\u00E9brancher le chargeur", L"Laisser branch\u00E9" },
        { L"Tirer sur le c\u00E2ble", L"Poser un tapis dessus", L"Lib\u00E9rer le c\u00E2ble" } };

    const int dawCode[DAW_NB][3] = {
        { 0, 1, 2 }, { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0}, { 0, 1, 2 },
        { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };

    // Explication affichee apres une mauvaise action (aucun point, aucun changement)
    const wchar_t* const dawErreur[DAW_NB][3] = {
        { L"Non ! Un fer qui chauffe seul peut provoquer un incendie.", L"", L"" },
        { L"Personne ne regarde : le bruit ne sert \u00E0 rien.", L"Changer de cha\u00EEne n'\u00E9conomise rien.", L"" },
        { L"", L"Ce n'est pas l'ampoule le probl\u00E8me : il fait jour.", L"Il fait grand jour : cette lumi\u00E8re gaspille de l'\u00E9nergie." },
        { L"Un tableau ne d\u00E9tecte pas la fum\u00E9e !", L"", L"Sans d\u00E9tecteur, un incendie est d\u00E9couvert trop tard." },
        { L"La clim lutte toujours contre l'air du dehors !", L"", L"" },
        { L"Ne branche jamais rien sur une prise ab\u00EEm\u00E9e !", L"Une prise cass\u00E9e reste dangereuse : il faut la r\u00E9parer.", L"" },
        { L"", L"Ne touche jamais un c\u00E2ble d\u00E9nud\u00E9 : risque d'\u00E9lectrocution !", L"Le scotch ne suffit pas : \u00E9loigne-toi du c\u00E2ble !" },
        { L"Ce n'est pas la solution : d\u00E9branche le chargeur inutile.", L"", L"Un chargeur branch\u00E9 consomme pour rien." },
        { L"Tirer sur un c\u00E2ble coinc\u00E9 peut l'ab\u00EEmer !", L"Un tapis ne r\u00E8gle rien : le c\u00E2ble reste \u00E9cras\u00E9.", L"" } };

    // Ancre du petit badge "valide" et du "+100" pour chaque situation
    const sf::Vector2f dawBadge[DAW_NB] = {
        { 300.f, 396.f }, { 826.f, 282.f }, { 640.f, 228.f }, { 500.f, 80.f }, { 556.f, 162.f },
        { 976.f, 316.f }, { 858.f, 584.f }, { 966.f, 398.f }, { 636.f, 508.f } };

    // ---- Panneau de victoire (meme emplacement et meme style que les autres stages) ----
    sf::RectangleShape dawVictoireOmbre({ 680.f, 300.f });
    dawVictoireOmbre.setPosition({ 164.f, 194.f });
    dawVictoireOmbre.setFillColor(sf::Color(0, 0, 0, 70));

    sf::RectangleShape dawVictoireFond({ 680.f, 300.f });
    dawVictoireFond.setPosition({ 160.f, 190.f });
    dawVictoireFond.setFillColor(sf::Color(18, 34, 66, 244));
    dawVictoireFond.setOutlineThickness(3.f);
    dawVictoireFond.setOutlineColor(sf::Color(240, 200, 90));

    sf::RectangleShape dawVictoireBarre({ 10.f, 300.f });
    dawVictoireBarre.setPosition({ 160.f, 190.f });
    dawVictoireBarre.setFillColor(sf::Color(255, 140, 40));

    sf::Text dawVictoireTitre(font, L"BRAVO !", 46);
    dawVictoireTitre.setStyle(sf::Text::Bold);
    dawVictoireTitre.setFillColor(sf::Color(255, 215, 90));
    dawVictoireTitre.setOutlineThickness(2.f);
    dawVictoireTitre.setOutlineColor(sf::Color(150, 80, 20));
    centrerTexte(dawVictoireTitre, { 505.f, 246.f });

    sf::Text dawVictoireSousTitre(font, L"TON SALON EST MAINTENANT PLUS S\u00DBR ET PLUS \u00C9CONOME.", 19);
    dawVictoireSousTitre.setStyle(sf::Text::Bold);
    dawVictoireSousTitre.setFillColor(sf::Color(255, 255, 255));
    {
        // le texte doit toujours tenir dans le panneau
        const float largeur = dawVictoireSousTitre.getLocalBounds().size.x;
        if (largeur > 620.f)
            dawVictoireSousTitre.setScale({ 620.f / largeur, 620.f / largeur });
    }
    centrerTexte(dawVictoireSousTitre, { 505.f, 306.f });

    sf::Text dawVictoireScore(font, L"", 26);          // rempli au moment de la victoire
    dawVictoireScore.setStyle(sf::Text::Bold);
    dawVictoireScore.setFillColor(sf::Color(250, 205, 70));

    sf::Text dawVictoireTemps(font, L"", 18);          // rempli au moment de la victoire
    dawVictoireTemps.setFillColor(sf::Color(240, 215, 130));

    sf::RectangleShape dawBoutonRejouer({ 240.f, 50.f });
    dawBoutonRejouer.setPosition({ 245.f, 420.f });
    dawBoutonRejouer.setFillColor(sf::Color(220, 145, 65));

    sf::RectangleShape dawBoutonAccueil({ 240.f, 50.f });
    dawBoutonAccueil.setPosition({ 525.f, 420.f });
    dawBoutonAccueil.setFillColor(sf::Color(60, 130, 190));

    sf::Text dawTexteRejouer(font, L"REJOUER", 20);
    dawTexteRejouer.setFillColor(sf::Color::White);
    centrerTexte(dawTexteRejouer, { 365.f, 445.f });

    sf::Text dawTexteAccueil(font, L"ACCUEIL", 20);
    dawTexteAccueil.setFillColor(sf::Color::White);
    centrerTexte(dawTexteAccueil, { 645.f, 445.f });

    // ---- Petits outils ----
    auto dawNow = [&]() -> float
        {
            return horlogeMenu.getElapsedTime().asSeconds();
        };
    auto dawProg = [](float now, float t0, float duree) -> float
        {
            return std::clamp((now - t0) / duree, 0.f, 1.f);
        };
    auto dawEase = [](float u) -> float
        {
            return u * u * (3.f - 2.f * u);
        };
    auto dawLerp = [](float a, float b, float u) -> float
        {
            return a + (b - a) * u;
        };
    auto dawMix = [](sf::Color a, sf::Color b, float u) -> sf::Color
        {
            u = std::clamp(u, 0.f, 1.f);
            return sf::Color(
                static_cast<std::uint8_t>(a.r + (b.r - a.r) * u),
                static_cast<std::uint8_t>(a.g + (b.g - a.g) * u),
                static_cast<std::uint8_t>(a.b + (b.b - a.b) * u),
                static_cast<std::uint8_t>(a.a + (b.a - a.a) * u));
        };

    // Remise a zero complete du stage DAW (appelee a chaque entree + bouton REJOUER)
    auto reinitialiserDaw = [&]()
        {
            for (int i = 0; i < DAW_NB; i++)
                dawResolue[i] = false;
            dawNbResolues = 0;
            dawScore = 0;
            dawTermine = false;
            dawTempsFin = 0.f;
            dawDebut = horlogeMenu.getElapsedTime().asSeconds();
            dawSel = -1;
            dawSelElem = 0;
            dawFerEtape = 0;
            dawFerT1 = dawFerT2 = -100.f;
            dawTvAllumee = true;
            dawTvT = -100.f;
            dawLampeAllumee[0] = dawLampeAllumee[1] = true;
            dawLampeT[0] = dawLampeT[1] = -100.f;
            dawDetecteur = false;
            dawDetecteurT = -100.f;
            dawClim = 0;
            dawClimT = -100.f;
            dawPriseSignalee = false;
            dawPriseT = -100.f;
            dawCableSecurise = false;
            dawCableT = -100.f;
            dawChargeurDebranche = false;
            dawChargeurT = -100.f;
            dawTableLiberee = false;
            dawTableT = -100.f;
            dawBarre = 0.f;
            dawMsgTexte = L"Observe bien le salon : 9 situations t'attendent !";
            dawMsgFin = dawDebut + 7.f;
            dawMsgType = 0;
            dawFlottants.clear();
        };

    // Decalage horizontal de la table basse (elle glisse vers la gauche quand on libere le cable)
    auto dawTableDx = [&](float now) -> float
        {
            return dawTableLiberee ? -46.f * dawEase(dawProg(now, dawTableT, 0.8f)) : 0.f;
        };

    // ---- Zones cliquables (premier plan d'abord). Elles suivent l'etat des objets. ----
    auto dawZones = [&](float now) -> std::vector<DawZone>
        {
            std::vector<DawZone> z;
            // 0 : fer (a plat, puis debout sur son support)
            if (dawFerEtape == 0)
                z.push_back({ 0, 0, sf::FloatRect({ 108.f, 466.f }, { 134.f, 52.f }) });
            else
                z.push_back({ 0, 0, sf::FloatRect({ 244.f, 398.f }, { 64.f, 104.f }) });
            // 6 : cable denude (zone de la rallonge abimee)
            z.push_back({ 6, 0, sf::FloatRect({ 786.f, 586.f }, { 70.f, 34.f }) });
            // 8 : table basse (suit son deplacement)
            z.push_back({ 8, 0, sf::FloatRect({ 446.f + dawTableDx(now), 508.f }, { 196.f, 90.f }) });
            // 7 : chargeur (sur la prise, puis pose par terre)
            if (!dawChargeurDebranche)
                z.push_back({ 7, 0, sf::FloatRect({ 932.f, 396.f }, { 34.f, 70.f }) });
            else
                z.push_back({ 7, 0, sf::FloatRect({ 898.f, 446.f }, { 48.f, 36.f }) });
            // 5 : prise endommagee
            z.push_back({ 5, 0, sf::FloatRect({ 936.f, 313.f }, { 44.f, 44.f }) });
            // 2 : les deux lampes
            z.push_back({ 2, 0, sf::FloatRect({ 570.f, 226.f }, { 72.f, 220.f }) });
            z.push_back({ 2, 1, sf::FloatRect({ 846.f, 338.f }, { 56.f, 60.f }) });
            // 1 : television
            z.push_back({ 1, 0, sf::FloatRect({ 658.f, 278.f }, { 168.f, 98.f }) });
            // 4 : climatiseur + fenetre
            z.push_back({ 4, 0, sf::FloatRect({ 398.f, 156.f }, { 164.f, 56.f }) });
            z.push_back({ 4, 1, sf::FloatRect({ 44.f, 164.f }, { 252.f, 240.f }) });
            // 3 : emplacement du detecteur de fumee au plafond
            z.push_back({ 3, 0, sf::FloatRect({ 460.f, 76.f }, { 40.f, 40.f }) });
            return z;
        };

    auto dawZoneEn = [&](sf::Vector2f p, float now) -> int
        {
            const std::vector<DawZone> z = dawZones(now);
            for (int i = 0; i < static_cast<int>(z.size()); i++)
                // MODIF : la zone teste elle-meme le point
                if (z[static_cast<std::size_t>(i)].contient(p))
                    return i;
            return -1;
        };

    // Zone actuellement selectionnee
    auto dawZoneSel = [&](float now) -> DawZone
        {
            const std::vector<DawZone> z = dawZones(now);
            for (const DawZone& d : z)
                if (d.estCible(dawSel, dawSelElem))
                    return d;
            return DawZone();   // aucune selection : zone vide
        };

    // Actions proposees pour la situation (le fer deja pose sur son support n'offre plus "Placer")
    auto dawChoix = [&](int sit) -> std::vector<int>
        {
            std::vector<int> v;
            for (int s = 0; s < 3; s++)
            {
                if (sit == 0 && dawFerEtape >= 1 && dawCode[0][s] == 1)
                    continue;
                v.push_back(s);
            }
            return v;
        };

    // Position du panneau d'action : on essaie plusieurs emplacements autour de l'objet
    // et on garde celui qui cache le moins de dangers.
    auto dawPanneauLayout = [&](float now) -> DawPanneau
        {
            const std::vector<int> slots = dawChoix(dawSel);
            const std::wstring desc = dawDescription[dawSel];
            const int lignes = 1 + static_cast<int>(std::count(desc.begin(), desc.end(), L'\n'));
            const float w = 280.f;
            const float yBoutons = 14.f + 22.f + 6.f + lignes * 17.f + 10.f;
            const float h = yBoutons + static_cast<float>(slots.size()) * 36.f + 8.f;

            const DawZone z = dawZoneSel(now);
            const std::vector<sf::Vector2f> cand = z.positionsPanneau(w, h);   // calcul fait par la zone

            const std::vector<DawZone> zones = dawZones(now);

            float meilleur = 1e30f;
            sf::Vector2f pos = cand[0];
            for (sf::Vector2f c : cand)
            {
                c.x = std::clamp(c.x, 8.f, 992.f - w);
                c.y = std::clamp(c.y, 70.f, 644.f - h);
                const sf::FloatRect r(c, { w, h });
                float pen = 0.f;
                for (const DawZone& d : zones)
                    pen += d.surfaceCouverte(r) * (d.estCible(dawSel, dawSelElem) ? 6.f : (d.estResolue(dawResolue) ? 0.2f : 1.f));
                pen += DawZone::aire(r, sf::FloatRect({ 0.f, 606.f }, { 1000.f, 44.f })) * 0.5f;   // bandeau de message
                pen += z.distanceDuCentre({ c.x + w / 2.f, c.y + h / 2.f }) * 0.5f;              // plutot pres de l'objet
                if (pen < meilleur)
                {
                    meilleur = pen;
                    pos = c;
                }
            }

            // le panneau cree lui-meme ses boutons
            return DawPanneau(sf::FloatRect(pos, { w, h }), slots, yBoutons);
        };

    // ---- Messages et validation ----
    auto dawAnnoncer = [&](const std::wstring& texte, int type)
        {
            dawMsgTexte = texte;
            dawMsgType = type;
            dawMsgFin = dawNow() + 3.4f;
        };

    // Prepare les textes de l'ecran de victoire
    auto dawPreparerVictoire = [&]()
        {
            const int secondes = static_cast<int>(dawTempsFin - dawDebut);
            dawVictoireScore.setString(L"SCORE FINAL : " + std::to_wstring(dawScore) + L" / 900");
            dawVictoireTemps.setString(L"SITUATIONS R\u00C9SOLUES : " + std::to_wstring(dawNbResolues) + L" / 9   -   TEMPS : "
                + std::to_wstring(secondes / 60) + L" MIN " + std::to_wstring(secondes % 60) + L" S");
            centrerTexte(dawVictoireScore, { 505.f, 358.f });
            centrerTexte(dawVictoireTemps, { 505.f, 394.f });
        };

    // Une situation complete : +100 points, une seule fois
    auto dawValider = [&](int sit)
        {
            if (dawResolue[sit])
                return;
            const float now = dawNow();
            dawResolue[sit] = true;
            dawNbResolues++;
            dawScore += 100;
            dawFlottants.push_back({ dawBadge[sit], now });
            dawSel = -1;
            std::cout << "DAW : situation " << (sit + 1) << " resolue ("
                << dawNbResolues << "/" << DAW_NB << ", score " << dawScore << ")" << std::endl;

            if (dawNbResolues >= DAW_NB)
            {
                dawTermine = true;
                dawTempsFin = now;
                dawPreparerVictoire();
            }
        };

    // Une action choisie dans le panneau
    auto dawAction = [&](int sit, int slot)
        {
            if (sit < 0 || sit >= DAW_NB || slot < 0 || slot > 2)
                return;
            const float now = dawNow();
            if (dawResolue[sit])
            {
                dawAnnoncer(L"Cette situation est d\u00E9j\u00E0 r\u00E9solue.", 2);
                dawSel = -1;
                return;
            }

            const int code = dawCode[sit][slot];
            if (code == 0)
            {
                // Mauvaise action : ni points, ni compteur, juste une explication
                dawAnnoncer(dawErreur[sit][slot], 2);
                return;
            }

            switch (sit)
            {
            case 0:     // fer : 1) support, 2) debrancher
                if (code == 1)
                {
                    dawFerEtape = 1;
                    dawFerT1 = now;
                    dawAnnoncer(L"Bien ! Le fer est sur son support. Il faut maintenant le d\u00E9brancher.", 1);
                }
                else if (dawFerEtape < 1)
                {
                    dawAnnoncer(L"Place d'abord le fer sur son support !", 2);
                }
                else
                {
                    dawFerEtape = 2;
                    dawFerT2 = now;
                    dawAnnoncer(L"Excellent ! Le fer est d\u00E9branch\u00E9 et refroidit.", 1);
                    dawValider(0);
                }
                break;
            case 1:
                dawTvAllumee = false;
                dawTvT = now;
                dawAnnoncer(L"Excellent ! La t\u00E9l\u00E9vision est maintenant \u00E9teinte.", 1);
                dawValider(1);
                break;
            case 2:
                if (!dawLampeAllumee[dawSelElem])
                {
                    dawAnnoncer(L"Cette lampe est d\u00E9j\u00E0 \u00E9teinte.", 2);
                    dawSel = -1;
                }
                else
                {
                    dawLampeAllumee[dawSelElem] = false;
                    dawLampeT[dawSelElem] = now;
                    if (!dawLampeAllumee[0] && !dawLampeAllumee[1])
                    {
                        dawAnnoncer(L"Excellent ! La lumi\u00E8re du soleil suffit.", 1);
                        dawValider(2);
                    }
                    else
                    {
                        dawAnnoncer(L"Bonne d\u00E9cision ! Il reste une lampe allum\u00E9e.", 1);
                        dawSel = -1;
                    }
                }
                break;
            case 3:
                dawDetecteur = true;
                dawDetecteurT = now;
                dawAnnoncer(L"Bonne d\u00E9cision ! Le d\u00E9tecteur de fum\u00E9e est install\u00E9.", 1);
                dawValider(3);
                break;
            case 4:
                dawClim = (code == 1) ? 1 : 2;
                dawClimT = now;
                dawAnnoncer(code == 1 ? L"Bonne d\u00E9cision ! La fen\u00EAtre est ferm\u00E9e." : L"Bonne d\u00E9cision ! La climatisation est arr\u00EAt\u00E9e.", 1);
                dawValider(4);
                break;
            case 5:
                dawPriseSignalee = true;
                dawPriseT = now;
                dawAnnoncer(L"Bien jou\u00E9 ! La prise est r\u00E9par\u00E9e : une prise neuve est install\u00E9e.", 1);
                dawValider(5);
                break;
            case 6:
                dawCableSecurise = true;
                dawCableT = now;
                dawAnnoncer(L"Bien jou\u00E9 ! Le c\u00E2ble est r\u00E9par\u00E9 : un c\u00E2ble neuf est install\u00E9.", 1);
                dawValider(6);
                break;
            case 7:
                dawChargeurDebranche = true;
                dawChargeurT = now;
                dawAnnoncer(L"Excellent ! Le chargeur est d\u00E9branch\u00E9.", 1);
                dawValider(7);
                break;
            case 8:
                dawTableLiberee = true;
                dawTableT = now;
                dawAnnoncer(L"Bien jou\u00E9 ! Le c\u00E2ble est lib\u00E9r\u00E9 et intact.", 1);
                dawValider(8);
                break;
            default:
                break;
            }
        };

    // Le panneau de victoire apparait 1,4 s apres la derniere situation (on voit le resultat)
    auto dawPanneauVisible = [&]() -> bool
        {
            return dawTermine && dawNow() - dawTempsFin >= 1.4f;
        };

    // Clic gauche dans le stage (coordonnees fenetre)
    auto dawClic = [&](sf::Vector2f p)
        {
            const float now = dawNow();

            // Ecran de victoire : seuls les 2 boutons repondent
            if (dawTermine)
            {
                if (!dawPanneauVisible())
                    return;
                if (dawBoutonRejouer.getGlobalBounds().contains(p))
                {
                    reinitialiserDaw();
                    std::cout << "DAW : on rejoue" << std::endl;
                }
                else if (dawBoutonAccueil.getGlobalBounds().contains(p))
                {
                    stageChoisi = 0;
                    menuActif = true;
                    menuActifn9iya = true;
                    ecranFinal = true;          // d'abord la conclusion, puis le menu
                    std::cout << "KHTWA : ecran final" << std::endl;
                }
                return;
            }

            // Le HUD ne declenche jamais d'interaction dans le salon
            if (p.y < 64.f)
                return;

            // 1) Panneau d'action ouvert : il capte les clics
            if (dawSel >= 0)
            {
                const DawPanneau pan = dawPanneauLayout(now);
                // MODIF : le panneau retrouve lui-meme le bouton clique
                const int slot = pan.actionAuPoint(p);
                if (slot >= 0)
                {
                    dawAction(dawSel, slot);
                    return;
                }
                if (pan.contient(p))
                    return;                       // clic dans le panneau, hors bouton : rien
            }

            // 2) Clic sur un objet du salon
            const std::vector<DawZone> zones = dawZones(now);
            const int idx = dawZoneEn(p, now);
            if (idx >= 0)
            {
                const DawZone& z = zones[static_cast<std::size_t>(idx)];
                if (z.estResolue(dawResolue))
                {
                    dawAnnoncer(L"Cette situation est d\u00E9j\u00E0 r\u00E9solue.", 2);
                    dawSel = -1;
                }
                else if (z.estLampeEteinte(dawLampeAllumee))
                {
                    dawAnnoncer(L"Cette lampe est d\u00E9j\u00E0 \u00E9teinte.", 2);
                    dawSel = -1;
                }
                else
                {
                    // MODIF : la zone indique la nouvelle selection
                    z.selectionner(dawSel, dawSelElem);
                    dawAnnoncer(dawAlerte[dawSel], (dawSel == 5 || dawSel == 6) ? 3 : 2);
                }
                return;
            }

            // 3) Clic dans le vide : on ferme le panneau
            dawSel = -1;
        };

    // Clavier : Echap ferme le panneau, 1 / 2 / 3 choisissent une action, Entree rejoue
    auto dawTouche = [&](sf::Keyboard::Key code)
        {
            if (dawTermine)
            {
                if (dawPanneauVisible() && code == sf::Keyboard::Key::Enter)
                {
                    reinitialiserDaw();
                }
                return;
            }
            if (code == sf::Keyboard::Key::Escape)
            {
                dawSel = -1;
                return;
            }
            if (dawSel < 0)
                return;
            int n = -1;
            if (code == sf::Keyboard::Key::Num1 || code == sf::Keyboard::Key::Numpad1) n = 0;
            else if (code == sf::Keyboard::Key::Num2 || code == sf::Keyboard::Key::Numpad2) n = 1;
            else if (code == sf::Keyboard::Key::Num3 || code == sf::Keyboard::Key::Numpad3) n = 2;
            if (n < 0)
                return;
            const std::vector<int> slots = dawChoix(dawSel);
            if (n < static_cast<int>(slots.size()))
                dawAction(dawSel, slots[static_cast<std::size_t>(n)]);
        };

    // ---- Outils de dessin DAW (formes avec transformation, degrades, lueurs, textes) ----
    auto dawPoly = [&](const std::vector<sf::Vector2f>& pts, sf::Color c,
        const sf::Transform& tf = sf::Transform::Identity)
        {
            sf::ConvexShape s(pts.size());
            for (std::size_t i = 0; i < pts.size(); i++)
                s.setPoint(i, pts[i]);
            s.setFillColor(c);
            sf::RenderStates etats;
            etats.transform = tf;
            window.draw(s, etats);
        };

    auto dawCerc = [&](sf::Vector2f centre, float r, sf::Color c,
        const sf::Transform& tf = sf::Transform::Identity, float sx = 1.f, float sy = 1.f)
        {
            sf::CircleShape s(r, 32);
            s.setOrigin({ r, r });
            s.setPosition(centre);
            s.setScale({ sx, sy });
            s.setFillColor(c);
            sf::RenderStates etats;
            etats.transform = tf;
            window.draw(s, etats);
        };

    // Rectangle avec transformation (x, y, largeur, hauteur dans le repere local)
    auto dawRect = [&](float x, float y, float w, float h, sf::Color c,
        const sf::Transform& tf = sf::Transform::Identity)
        {
            sf::RectangleShape s({ w, h });
            s.setPosition({ x, y });
            s.setFillColor(c);
            sf::RenderStates etats;
            etats.transform = tf;
            window.draw(s, etats);
        };

    auto dawGrad = [&](float x, float y, float w, float h, sf::Color c1, sf::Color c2, bool horizontal)
        {
            sf::VertexArray va(sf::PrimitiveType::TriangleStrip, 4);
            if (horizontal)
            {
                va[0] = sf::Vertex{ { x, y }, c1 };
                va[1] = sf::Vertex{ { x, y + h }, c1 };
                va[2] = sf::Vertex{ { x + w, y }, c2 };
                va[3] = sf::Vertex{ { x + w, y + h }, c2 };
            }
            else
            {
                va[0] = sf::Vertex{ { x, y }, c1 };
                va[1] = sf::Vertex{ { x, y + h }, c2 };
                va[2] = sf::Vertex{ { x + w, y }, c1 };
                va[3] = sf::Vertex{ { x + w, y + h }, c2 };
            }
            window.draw(va);
        };

    // Segment epais (cables, fils, tuyaux)
    auto dawSeg = [&](sf::Vector2f a, sf::Vector2f b, float ep, sf::Color c)
        {
            const sf::Vector2f d = b - a;
            const float len = std::sqrt(d.x * d.x + d.y * d.y);
            if (len < 0.01f)
                return;
            sf::RectangleShape s({ len, ep });
            s.setOrigin({ 0.f, ep / 2.f });
            s.setPosition(a);
            s.setRotation(sf::radians(std::atan2(d.y, d.x)));
            s.setFillColor(c);
            window.draw(s);
        };

    // Ligne brisee epaisse avec articulations rondes
    auto dawFil = [&](const std::vector<sf::Vector2f>& pts, float ep, sf::Color c)
        {
            for (std::size_t i = 0; i + 1 < pts.size(); i++)
                dawSeg(pts[i], pts[i + 1], ep, c);
            for (std::size_t i = 1; i + 1 < pts.size(); i++)
                dawCerc(pts[i], ep / 2.f, c);
            if (!pts.empty())
            {
                dawCerc(pts.front(), ep / 2.f, c);
                dawCerc(pts.back(), ep / 2.f, c);
            }
        };

    auto dawBezier = [&](sf::Vector2f a, sf::Vector2f b, sf::Vector2f c, sf::Vector2f d, int n)
        {
            std::vector<sf::Vector2f> v;
            for (int i = 0; i <= n; i++)
            {
                const float t = static_cast<float>(i) / static_cast<float>(n);
                const float u = 1.f - t;
                v.push_back(a * (u * u * u) + b * (3.f * u * u * t) + c * (3.f * u * t * t) + d * (t * t * t));
            }
            return v;
        };

    // Texte : mode 0 = coin haut-gauche, 1 = centre, 2 = aligne a droite, 3 = a gauche, centre en hauteur
    auto dawTexte = [&](const sf::String& s, unsigned taille, sf::Vector2f p, sf::Color c, bool gras, int mode)
        {
            sf::Text t(font, s, taille);
            if (gras)
                t.setStyle(sf::Text::Bold);
            t.setFillColor(c);
            const sf::FloatRect b = t.getLocalBounds();
            if (mode == 1)
                t.setOrigin({ b.position.x + b.size.x / 2.f, b.position.y + b.size.y / 2.f });
            else if (mode == 2)
                t.setOrigin({ b.position.x + b.size.x, b.position.y });
            else if (mode == 3)
                t.setOrigin({ b.position.x, b.position.y + b.size.y / 2.f });
            else
                t.setOrigin({ b.position.x, b.position.y });
            t.setPosition(p);
            window.draw(t);
        };

    // Lueur additive (lampes, television, voyants)
    auto dawLueur = [&](sf::Vector2f c, float rayon, sf::Color col, float intensite)
        {
            if (intensite <= 0.01f)
                return;
            sf::RenderStates etats;
            etats.blendMode = sf::BlendAdd;
            for (int i = 0; i < 7; i++)
            {
                const float k = 1.f - static_cast<float>(i) / 7.f;
                sf::CircleShape s(rayon * k, 40);
                s.setOrigin({ rayon * k, rayon * k });
                s.setPosition(c);
                s.setFillColor(sf::Color(col.r, col.g, col.b, alpha(static_cast<float>(col.a) * intensite)));
                window.draw(s, etats);
            }
        };

    // Mise en evidence discrete : voile leger + 4 coins
    auto dawCoins = [&](const sf::FloatRect& r, sf::Color c, float epais, float voile)
        {
            const float x0 = r.position.x - 3.f, y0 = r.position.y - 3.f;
            const float x1 = r.position.x + r.size.x + 3.f, y1 = r.position.y + r.size.y + 3.f;
            const float L = std::min(14.f, std::min(r.size.x, r.size.y) / 2.f + 3.f);
            if (voile > 0.f)
                qR(x0, y0, x1 - x0, y1 - y0, sf::Color(c.r, c.g, c.b, alpha(voile)));
            qR(x0, y0, L, epais, c);   qR(x0, y0, epais, L, c);
            qR(x1 - L, y0, L, epais, c);   qR(x1 - epais, y0, epais, L, c);
            qR(x0, y1 - epais, L, epais, c);   qR(x0, y1 - L, epais, L, c);
            qR(x1 - L, y1 - epais, L, epais, c);   qR(x1 - epais, y1 - L, epais, L, c);
        };

    // Prise murale (carree, 2 trous + broche)
    auto dawPrise = [&](float cx, float cy, float w)
        {
            qR(cx - w / 2.f + 2.f, cy - w / 2.f + 2.f, w, w, sf::Color(0, 0, 0, 40));
            qR(cx - w / 2.f, cy - w / 2.f, w, w, sf::Color(206, 204, 196));
            qR(cx - w / 2.f + 1.5f, cy - w / 2.f + 1.5f, w - 3.f, w - 3.f, sf::Color(252, 251, 247));
            qC(cx, cy, w * 0.34f, sf::Color(232, 230, 222));
            qC(cx, cy, w * 0.27f, sf::Color(244, 243, 238));
            qC(cx - w * 0.12f, cy, w * 0.06f, sf::Color(70, 66, 64));
            qC(cx + w * 0.12f, cy, w * 0.06f, sf::Color(70, 66, 64));
            qR(cx - 1.f, cy - w * 0.27f, 2.f, w * 0.1f, sf::Color(120, 116, 112));
        };

    // ------------------------------------------------------------------------
    // DAW : le salon, dessine dans l'ordre arriere -> avant
    // ------------------------------------------------------------------------
    auto dawDessinerSalon = [&](float tps)
        {
            const float now = tps;

            // Animations deduites de l'etat
            const float ouverture = (dawClim == 1) ? 1.f - dawEase(dawProg(now, dawClimT, 0.9f)) : 1.f;  // 1 = fenetre ouverte
            const bool climOn = (dawClim != 2);
            const float climLum = (dawClim == 2) ? 1.f - dawProg(now, dawClimT, 0.5f) : 1.f;
            const float tvLum = dawTvAllumee ? 1.f : 1.f - dawEase(dawProg(now, dawTvT, 0.7f));
            float lampeLum[2];
            for (int i = 0; i < 2; i++)
                lampeLum[i] = dawLampeAllumee[i] ? 1.f : 1.f - dawEase(dawProg(now, dawLampeT[i], 1.0f));
            const float dx = dawTableDx(now);

            // ================= 1. PLAFOND, MUR, FRISE ZELLIGE =================
            dawGrad(0.f, 0.f, 1000.f, 124.f, sf::Color(252, 248, 238), sf::Color(238, 229, 212), false);
            dawGrad(0.f, 132.f, 1000.f, 312.f, sf::Color(250, 240, 220), sf::Color(228, 210, 180), true);
            qR(0.f, 122.f, 1000.f, 10.f, sf::Color(226, 212, 188));          // corniche
            qR(0.f, 122.f, 1000.f, 2.f, sf::Color(255, 252, 244));
            qZel(0.f, 132.f, 1000.f, 16.f, sf::Color(250, 244, 230), sf::Color(45, 85, 175), sf::Color(236, 140, 50));
            qR(0.f, 148.f, 1000.f, 3.f, sf::Color(236, 140, 50));
            qR(0.f, 151.f, 1000.f, 2.f, sf::Color(30, 58, 120));
            qR(0.f, 436.f, 1000.f, 8.f, sf::Color(168, 120, 80));            // plinthe
            qR(0.f, 436.f, 1000.f, 2.f, sf::Color(196, 150, 104));

            // ================= 2. FENETRE (cadre, ciel, ville, battants) =================
            qR(46.f, 166.f, 248.f, 226.f, sf::Color(0, 0, 0, 30));
            qR(44.f, 164.f, 252.f, 228.f, sf::Color(250, 245, 236));          // cadre exterieur
            qR(44.f, 164.f, 252.f, 3.f, sf::Color(30, 58, 120));
            // ciel + soleil
            dawGrad(58.f, 178.f, 224.f, 202.f, sf::Color(96, 170, 236), sf::Color(214, 234, 246), false);
            qC(176.f, 240.f, 54.f, sf::Color(255, 236, 150, 50));
            qC(176.f, 240.f, 36.f, sf::Color(255, 240, 160, 90));
            qC(176.f, 240.f, 21.f, sf::Color(255, 246, 190));
            // nuages qui derivent doucement
            {
                const float nx = 78.f + std::fmod(tps * 3.f, 150.f);
                qC(nx, 214.f, 11.f, sf::Color(255, 255, 255, 215));
                qC(nx + 13.f, 209.f, 14.f, sf::Color(255, 255, 255, 215));
                qC(nx + 28.f, 215.f, 10.f, sf::Color(255, 255, 255, 215));
                const float nx2 = 70.f + std::fmod(tps * 2.f + 70.f, 150.f);
                qC(nx2, 268.f, 8.f, sf::Color(255, 255, 255, 190));
                qC(nx2 + 10.f, 264.f, 10.f, sf::Color(255, 255, 255, 190));
                qC(nx2 + 21.f, 269.f, 7.f, sf::Color(255, 255, 255, 190));
            }
            // ville blanche et beige (pas de plante)
            qR(58.f, 358.f, 224.f, 22.f, sf::Color(226, 206, 170));
            qR(60.f, 350.f, 28.f, 30.f, sf::Color(226, 206, 170));
            qR(92.f, 340.f, 22.f, 40.f, sf::Color(240, 230, 206));
            qC(103.f, 340.f, 10.f, sf::Color(45, 85, 175), 1.f, 0.9f);
            qR(118.f, 356.f, 30.f, 24.f, sf::Color(214, 190, 152));
            qR(152.f, 346.f, 26.f, 34.f, sf::Color(236, 222, 194));
            qR(182.f, 358.f, 32.f, 22.f, sf::Color(222, 200, 164));
            qR(218.f, 338.f, 24.f, 42.f, sf::Color(244, 236, 214));
            qR(246.f, 352.f, 34.f, 28.f, sf::Color(226, 206, 170));
            qR(226.f, 300.f, 10.f, 40.f, sf::Color(244, 236, 214));           // minaret
            qR(224.f, 300.f, 14.f, 3.f, sf::Color(200, 160, 110));
            qC(231.f, 296.f, 6.f, sf::Color(236, 140, 50));
            qR(230.f, 284.f, 2.f, 10.f, sf::Color(200, 160, 110));
            for (int i = 0; i < 7; i++)
                qR(66.f + i * 30.f, 364.f + (i % 2) * 6.f, 5.f, 7.f, sf::Color(150, 120, 90, 150));

            // battants : gauche et droite, charnieres sur les bords (0 = ferme, 1 = grand ouvert)
            {
                const float a = ouverture * 1.26f;                // 72 degres
                const float c = std::cos(a);
                const float ext = 16.f * std::sin(a);
                auto battant = [&](float hx, float dir)
                    {
                        const float fx = hx + dir * 112.f * c;
                        dawPoly({ { hx, 178.f }, { fx, 178.f - ext }, { fx, 380.f + ext }, { hx, 380.f } }, sf::Color(250, 246, 238));
                        dawPoly({ { hx, 178.f }, { fx, 178.f - ext }, { fx, 182.f - ext }, { hx, 182.f } }, sf::Color(216, 204, 184));
                        const float gx0 = hx + dir * 7.f;
                        const float gx1 = fx - dir * 7.f * std::max(c, 0.3f);
                        dawPoly({ { gx0, 187.f }, { gx1, 187.f - ext * 0.8f }, { gx1, 371.f + ext * 0.8f }, { gx0, 371.f } },
                            sf::Color(190, 226, 250, 80));
                        // croisillon
                        dawPoly({ { hx, 277.f }, { fx, 277.f - ext * 0.03f }, { fx, 281.f - ext * 0.03f }, { hx, 281.f } }, sf::Color(250, 246, 238));
                        const float mx = (hx + fx) / 2.f;
                        dawPoly({ { mx - 2.f, 187.f - ext * 0.5f }, { mx + 2.f, 187.f - ext * 0.5f }, { mx + 2.f, 371.f + ext * 0.5f }, { mx - 2.f, 371.f + ext * 0.5f } }, sf::Color(250, 246, 238));
                        // reflet
                        dawPoly({ { gx0 + dir * 6.f, 200.f }, { gx0 + dir * 20.f * c, 200.f - ext * 0.5f }, { gx0 + dir * 4.f * c, 330.f + ext * 0.5f }, { gx0 + dir * 0.f, 330.f } },
                            sf::Color(255, 255, 255, 38));
                        // poignee doree
                        qC(fx - dir * 5.f * std::max(c, 0.3f), 281.f, 3.f, sf::Color(220, 175, 60));
                    };
                battant(58.f, 1.f);
                battant(282.f, -1.f);
            }
            qR(40.f, 388.f, 260.f, 12.f, sf::Color(238, 228, 210));           // rebord
            qR(40.f, 388.f, 260.f, 2.f, sf::Color(255, 252, 246));
            qR(40.f, 398.f, 260.f, 3.f, sf::Color(0, 0, 0, 35));

            // rideaux (ils bougent un peu quand la fenetre est ouverte)
            {
                qR(10.f, 155.f, 316.f, 5.f, sf::Color(126, 86, 52));          // tringle
                qC(10.f, 157.f, 6.f, sf::Color(220, 175, 60));
                qC(326.f, 157.f, 6.f, sf::Color(220, 175, 60));
                const float vent = ouverture * 4.f * std::sin(tps * 1.6f);
                for (int i = 0; i < 4; i++)                                    // rideau gauche
                {
                    const float x = 18.f + i * 14.5f;
                    const sf::Color c1 = (i % 2 == 0) ? sf::Color(238, 186, 112) : sf::Color(224, 162, 90);
                    dawPoly({ { x, 160.f }, { x + 14.5f, 160.f }, { x + 14.5f + vent * 0.2f, 438.f }, { x + vent * 0.2f, 438.f } }, c1);
                }
                for (int i = 0; i < 4; i++)                                    // rideau droit
                {
                    const float x = 268.f + i * 12.f;
                    const sf::Color c1 = (i % 2 == 0) ? sf::Color(238, 186, 112) : sf::Color(224, 162, 90);
                    dawPoly({ { x, 160.f }, { x + 12.f, 160.f }, { x + 12.f + vent * 0.5f, 438.f }, { x + vent * 0.5f, 438.f } }, c1);
                }
                qR(18.f, 304.f, 58.f, 7.f, sf::Color(45, 85, 175));            // embrasses bleues
                qR(268.f, 304.f, 48.f, 7.f, sf::Color(45, 85, 175));
                qC(76.f, 308.f, 4.f, sf::Color(250, 205, 70));
                qC(268.f, 308.f, 4.f, sf::Color(250, 205, 70));
                qR(18.f, 428.f, 58.f, 10.f, sf::Color(196, 134, 70, 120));
                qR(268.f, 428.f, 48.f, 10.f, sf::Color(196, 134, 70, 120));
            }

            // ================= 3. DECORATIONS MURALES =================
            // plat en cuivre entre la fenetre et le climatiseur
            qC(354.f, 238.f, 25.f, sf::Color(0, 0, 0, 30));
            qC(352.f, 236.f, 24.f, sf::Color(190, 112, 48));
            qC(352.f, 236.f, 21.f, sf::Color(228, 152, 72));
            qC(352.f, 236.f, 14.f, sf::Color(196, 120, 52));
            qC(352.f, 236.f, 6.f, sf::Color(250, 205, 70));
            for (int i = 0; i < 8; i++)
            {
                const float an = i * DAW_PI / 4.f;
                qC(352.f + 17.5f * std::cos(an), 236.f + 17.5f * std::sin(an), 2.f, sf::Color(255, 226, 160));
            }
            // panneau de zellige encadre (mur de droite)
            qR(912.f, 162.f, 80.f, 110.f, sf::Color(0, 0, 0, 30));
            qR(910.f, 160.f, 80.f, 110.f, sf::Color(150, 100, 60));
            qZel(915.f, 165.f, 70.f, 100.f, sf::Color(250, 244, 230), sf::Color(45, 85, 175), sf::Color(236, 140, 50));
            qR(915.f, 165.f, 70.f, 3.f, sf::Color(236, 140, 50));
            qR(915.f, 262.f, 70.f, 3.f, sf::Color(236, 140, 50));

            // ================= 4. CLIMATISEUR =================
            {
                qR(404.f, 214.f, 152.f, 6.f, sf::Color(0, 0, 0, 30));
                qR(400.f, 160.f, 160.f, 46.f, sf::Color(246, 248, 252));
                qR(400.f, 160.f, 160.f, 12.f, sf::Color(255, 255, 255, 170));
                qR(400.f, 198.f, 160.f, 8.f, sf::Color(214, 220, 228));
                for (int i = 0; i < 10; i++)
                    qR(410.f + i * 7.f, 166.f, 4.f, 2.f, sf::Color(205, 212, 222));
                // volet : ouvert quand la clim souffle, ferme sinon
                if (climOn && climLum > 0.5f)
                    dawPoly({ { 404.f, 206.f }, { 556.f, 206.f }, { 550.f, 218.f }, { 410.f, 218.f } }, sf::Color(176, 186, 202));
                else
                    dawPoly({ { 404.f, 206.f }, { 556.f, 206.f }, { 556.f, 210.f }, { 404.f, 210.f } }, sf::Color(196, 204, 216));
                // afficheur + voyant (orange, jamais vert)
                qR(498.f, 172.f, 48.f, 18.f, sf::Color(24, 34, 60));
                if (climLum > 0.05f)
                {
                    dawTexte(L"18\u00B0C", 13, { 522.f, 181.f }, sf::Color(110, 190, 255, alpha(255.f * climLum)), true, 1);
                    qC(488.f, 181.f, 3.f, sf::Color(255, 170, 60, alpha(255.f * climLum)));
                }
                else
                {
                    qC(488.f, 181.f, 3.f, sf::Color(150, 150, 156));
                }
            }

            // ================= 5. PRISES MURALES + EMPLACEMENT DU DETECTEUR =================
            dawPrise(340.f, 414.f, 28.f);                                      // prise du fer
            dawPrise(948.f, 414.f, 28.f);                                      // prise du chargeur

            // prise endommagee : fissures, coin casse, traces de brulure -> prise neuve une fois reparee
            {
                const float cx = 958.f, cy = 335.f;
                if (dawPriseSignalee)
                {
                    dawPrise(cx, cy, 36.f);
                    const float u = dawProg(now, dawPriseT, 0.9f);
                    if (u < 1.f)
                    {
                        qRing(cx, cy, 14.f + 18.f * u, 2.f, sf::Color(250, 205, 70, alpha(200.f * (1.f - u))));
                        for (int i = 0; i < 4; i++)
                        {
                            const float an = i * DAW_PI / 2.f + DAW_PI / 4.f;
                            qC(cx + (10.f + 20.f * u) * std::cos(an), cy + (10.f + 20.f * u) * std::sin(an), 2.6f * (1.f - u),
                                sf::Color(255, 240, 160, alpha(255.f * (1.f - u))), 1.f, 1.f, 4);
                        }
                    }
                }
                else
                {
                    qC(cx, cy - 30.f, 22.f, sf::Color(70, 58, 50, 55), 1.f, 0.8f);     // suie sur le mur
                    qR(cx - 18.f, cy - 18.f, 40.f, 40.f, sf::Color(0, 0, 0, 40));
                    qR(cx - 20.f, cy - 20.f, 40.f, 40.f, sf::Color(196, 190, 176));
                    qR(cx - 18.5f, cy - 18.5f, 37.f, 37.f, sf::Color(240, 234, 218));
                    qC(cx, cy, 12.f, sf::Color(222, 214, 198));
                    qC(cx, cy, 9.5f, sf::Color(234, 228, 212));
                    qC(cx - 4.5f, cy, 2.6f, sf::Color(30, 20, 16));
                    qC(cx + 4.5f, cy, 2.6f, sf::Color(30, 20, 16));
                    qC(cx - 5.f, cy - 1.f, 7.f, sf::Color(40, 30, 24, 120));
                    qC(cx + 7.f, cy + 1.f, 6.f, sf::Color(40, 30, 24, 100));
                    dawPoly({ { cx + 4.f, cy - 19.f }, { cx + 19.f, cy - 19.f }, { cx + 19.f, cy - 4.f }, { cx + 12.f, cy - 9.f }, { cx + 7.f, cy - 13.f } },
                        sf::Color(58, 44, 36));
                    dawFil({ { cx + 10.f, cy - 10.f }, { cx + 3.f, cy - 3.f }, { cx + 8.f, cy + 5.f }, { cx - 2.f, cy + 11.f }, { cx - 7.f, cy + 19.f } },
                        2.f, sf::Color(52, 44, 40));
                    dawFil({ { cx + 3.f, cy - 3.f }, { cx - 8.f, cy - 8.f }, { cx - 15.f, cy - 17.f } }, 1.6f, sf::Color(52, 44, 40));
                    dawFil({ { cx + 8.f, cy + 5.f }, { cx + 17.f, cy + 9.f } }, 1.6f, sf::Color(52, 44, 40));
                    if (std::sin(tps * 9.f) > 0.82f)
                    {
                        qC(cx - 5.f, cy - 4.f, 2.6f, sf::Color(255, 220, 90));
                        qC(cx - 5.f, cy - 4.f, 5.f, sf::Color(255, 170, 60, 90));
                    }
                }
            }

            // detecteur de fumee : emplacement vide, puis detecteur installe
            {
                const float cx = 480.f, cy = 96.f;
                if (!dawDetecteur)
                {
                    qRing(cx, cy, 15.f, 2.f, sf::Color(196, 188, 174));            // platine de fixation
                    qC(cx, cy, 13.f, sf::Color(232, 224, 208));
                    qC(cx - 8.f, cy, 2.f, sf::Color(150, 140, 128));               // 2 vis
                    qC(cx + 8.f, cy, 2.f, sf::Color(150, 140, 128));
                    for (int i = 0; i < 12; i++)                                   // pointilles autour
                    {
                        const float an = i * DAW_PI / 6.f;
                        qC(cx + 22.f * std::cos(an), cy + 22.f * std::sin(an), 1.6f, sf::Color(120, 150, 190, 170));
                    }
                }
                else
                {
                    const float p = dawProg(now, dawDetecteurT, 0.45f);
                    const float m = p + 0.18f * std::sin(p * DAW_PI);
                    qC(cx + 2.f, cy + 4.f, 16.f * m, sf::Color(0, 0, 0, 40));
                    qC(cx, cy, 16.f * m, sf::Color(250, 250, 252));
                    qRing(cx, cy, 16.f * m, 2.f, sf::Color(205, 208, 214));
                    qC(cx, cy, 10.f * m, sf::Color(236, 238, 242));
                    for (int i = 0; i < 4; i++)
                        qR(cx - 8.f * m, cy - 7.f * m + i * 4.f * m, 16.f * m, 1.2f, sf::Color(205, 208, 214));
                    qC(cx, cy, 4.f * m, sf::Color(222, 226, 232));
                    // voyant rouge qui clignote doucement
                    const float bl = 0.5f + 0.5f * std::sin(tps * 4.f);
                    qC(cx + 11.f * m, cy - 9.f * m, 2.2f, sf::Color(230, 50, 50, alpha(110.f + 145.f * bl)));
                    // petites ondes a l'installation
                    const float o = dawProg(now, dawDetecteurT, 1.4f);
                    if (o < 1.f)
                    {
                        qRing(cx, cy, 16.f + 30.f * o, 2.f, sf::Color(90, 160, 230, alpha(130.f * (1.f - o))));
                        qRing(cx, cy, 16.f + 18.f * o, 2.f, sf::Color(90, 160, 230, alpha(100.f * (1.f - o))));
                    }
                }
            }

            // ================= 6. SOL : PARQUET + LUMIERE DU SOLEIL =================
            dawGrad(0.f, 444.f, 1000.f, 206.f, sf::Color(208, 162, 110), sf::Color(176, 126, 80), false);
            {
                sf::VertexArray lignes(sf::PrimitiveType::Lines);
                const sf::Color cl(120, 84, 52, 80);
                float yPrec = 444.f;
                for (int k = 1; k <= 10; k++)
                {
                    const float yy = 444.f + 206.f * std::pow(static_cast<float>(k) / 10.f, 1.5f);
                    lignes.append(sf::Vertex{ { 0.f, yy }, cl });
                    lignes.append(sf::Vertex{ { 1000.f, yy }, cl });
                    // joints verticaux en perspective, decales une rangee sur deux
                    const float decal = (k % 2) * 35.f;
                    for (int m = -6; m < 24; m++)
                    {
                        const float x0 = decal + m * 70.f;
                        const float xa = 500.f + (x0 - 500.f) * (yPrec - 120.f) / 324.f;
                        const float xb = 500.f + (x0 - 500.f) * (yy - 120.f) / 324.f;
                        lignes.append(sf::Vertex{ { xa, yPrec }, cl });
                        lignes.append(sf::Vertex{ { xb, yy }, cl });
                    }
                    yPrec = yy;
                }
                window.draw(lignes);
            }

            // ================= 7. TAPIS MAROCAIN =================
            qP({ { 372.f, 486.f }, { 742.f, 486.f }, { 806.f, 636.f }, { 310.f, 636.f } }, sf::Color(232, 212, 176));
            qP({ { 382.f, 491.f }, { 732.f, 491.f }, { 794.f, 630.f }, { 322.f, 630.f } }, sf::Color(45, 85, 175));
            qP({ { 394.f, 498.f }, { 720.f, 498.f }, { 778.f, 622.f }, { 338.f, 622.f } }, sf::Color(242, 228, 198));
            qP({ { 557.f, 514.f }, { 668.f, 562.f }, { 557.f, 608.f }, { 446.f, 562.f } }, sf::Color(45, 85, 175));
            qP({ { 557.f, 528.f }, { 636.f, 562.f }, { 557.f, 594.f }, { 478.f, 562.f } }, sf::Color(236, 140, 50));
            qP({ { 557.f, 542.f }, { 606.f, 562.f }, { 557.f, 582.f }, { 508.f, 562.f } }, sf::Color(250, 205, 70));
            qP({ { 557.f, 552.f }, { 580.f, 562.f }, { 557.f, 572.f }, { 534.f, 562.f } }, sf::Color(45, 85, 175));
            for (int i = 0; i < 9; i++)                                        // petits losanges de la bordure
            {
                const float f = (i + 0.5f) / 9.f;
                qC(dawLerp(396.f, 718.f, f), 494.5f, 3.f, sf::Color(236, 140, 50), 1.f, 1.f, 4);
                qC(dawLerp(334.f, 784.f, f), 626.f, 3.5f, sf::Color(236, 140, 50), 1.f, 1.f, 4);
            }
            for (int i = 0; i < 12; i++)                                       // franges
            {
                qR(dawLerp(318.f, 800.f, (i + 0.5f) / 12.f), 636.f, 2.f, 5.f, sf::Color(220, 198, 160));
                qR(dawLerp(376.f, 738.f, (i + 0.5f) / 12.f), 481.f, 2.f, 5.f, sf::Color(220, 198, 160));
            }
            // tache de soleil (la fenetre est grande ouverte sur le matin)
            qP({ { 96.f, 446.f }, { 270.f, 446.f }, { 438.f, 612.f }, { 178.f, 612.f } }, sf::Color(255, 238, 160, 42));
            qP({ { 180.f, 446.f }, { 188.f, 446.f }, { 322.f, 612.f }, { 308.f, 612.f } }, sf::Color(150, 110, 70, 22));
            qP({ { 100.f, 446.f }, { 112.f, 446.f }, { 202.f, 612.f }, { 188.f, 612.f } }, sf::Color(255, 250, 220, 24));

            // ================= 8. MEUBLE TV + TELEVISION =================
            qC(739.f, 441.f, 100.f, sf::Color(0, 0, 0, 40), 1.f, 0.1f);
            qR(648.f, 438.f, 186.f, 6.f, sf::Color(70, 48, 32));
            qR(648.f, 374.f, 186.f, 64.f, sf::Color(116, 78, 52));
            qR(646.f, 372.f, 190.f, 8.f, sf::Color(138, 96, 64));
            qR(646.f, 372.f, 190.f, 2.f, sf::Color(170, 124, 86));
            qR(654.f, 384.f, 84.f, 48.f, sf::Color(102, 68, 44));
            qR(744.f, 384.f, 82.f, 48.f, sf::Color(102, 68, 44));
            qR(654.f, 384.f, 84.f, 2.f, sf::Color(150, 106, 72));
            qR(744.f, 384.f, 82.f, 2.f, sf::Color(150, 106, 72));
            qP({ { 696.f, 400.f }, { 708.f, 408.f }, { 696.f, 416.f }, { 684.f, 408.f } }, sf::Color(236, 140, 50));   // incrustations
            qP({ { 696.f, 404.f }, { 703.f, 408.f }, { 696.f, 412.f }, { 689.f, 408.f } }, sf::Color(250, 205, 70));
            qP({ { 785.f, 400.f }, { 797.f, 408.f }, { 785.f, 416.f }, { 773.f, 408.f } }, sf::Color(236, 140, 50));
            qP({ { 785.f, 404.f }, { 792.f, 408.f }, { 785.f, 412.f }, { 778.f, 408.f } }, sf::Color(250, 205, 70));
            qC(731.f, 408.f, 2.5f, sf::Color(250, 205, 70));                  // poignees dorees
            qC(751.f, 408.f, 2.5f, sf::Color(250, 205, 70));
            // television
            qR(716.f, 369.f, 50.f, 5.f, sf::Color(40, 42, 50));
            qR(661.f, 282.f, 160.f, 90.f, sf::Color(22, 24, 30));
            qR(661.f, 282.f, 160.f, 2.f, sf::Color(70, 74, 86));
            qR(665.f, 286.f, 152.f, 82.f, sf::Color(14, 16, 22));
            if (tvLum > 0.01f)
            {
                const std::uint8_t aa = alpha(255.f * tvLum);
                dawGrad(665.f, 286.f, 152.f, 82.f, sf::Color(96, 170, 236, aa), sf::Color(252, 196, 124, aa), false);
                qC(665.f + 40.f + std::fmod(tps * 5.f, 70.f), 322.f, 12.f, sf::Color(255, 238, 160, aa));
                qR(665.f, 338.f, 152.f, 18.f, sf::Color(60, 84, 150, aa));
                for (int i = 0; i < 8; i++)
                    qR(669.f + i * 19.f, 334.f + (i % 3) * 4.f, 12.f, 22.f - (i % 3) * 4.f, sf::Color(40, 62, 120, aa));
                qR(665.f, 356.f, 152.f, 12.f, sf::Color(18, 34, 66, aa));
                qR(665.f + std::fmod(tps * 36.f, 140.f), 358.f, 20.f, 8.f, sf::Color(236, 140, 50, aa));
                qR(671.f, 290.f, 26.f, 9.f, sf::Color(236, 140, 50, aa));
                qR(671.f, 290.f, 26.f, 2.f, sf::Color(255, 255, 255, alpha(120.f * tvLum)));
            }
            else
            {
                dawPoly({ { 672.f, 288.f }, { 700.f, 288.f }, { 672.f, 330.f } }, sf::Color(255, 255, 255, 14));    // reflet ecran noir
                qC(741.f, 376.f, 1.6f, sf::Color(210, 60, 50));                                                       // veille
            }

            // ================= 9. CANAPE MAROCAIN MODERNE =================
            qC(477.f, 450.f, 118.f, sf::Color(0, 0, 0, 44), 1.f, 0.11f);
            qR(380.f, 440.f, 8.f, 12.f, sf::Color(98, 64, 40));
            qR(566.f, 440.f, 8.f, 12.f, sf::Color(98, 64, 40));
            qR(386.f, 340.f, 182.f, 66.f, sf::Color(44, 82, 158));            // dossier
            qR(386.f, 340.f, 182.f, 4.f, sf::Color(70, 112, 190));
            for (int i = 0; i < 3; i++)                                         // coussins de dossier
            {
                qR(392.f + i * 60.f, 350.f, 56.f, 48.f, sf::Color(64, 106, 186));
                qR(392.f + i * 60.f, 350.f, 56.f, 5.f, sf::Color(92, 134, 208));
                qC(420.f + i * 60.f, 376.f, 2.2f, sf::Color(30, 58, 120));
            }
            qR(386.f, 398.f, 182.f, 36.f, sf::Color(72, 114, 194));           // assise
            qR(386.f, 424.f, 182.f, 10.f, sf::Color(50, 88, 166));
            qR(476.f, 400.f, 2.f, 30.f, sf::Color(50, 88, 166));
            qC(380.f, 376.f, 14.f, sf::Color(40, 74, 146));                    // accoudoirs arrondis
            qR(366.f, 376.f, 28.f, 64.f, sf::Color(40, 74, 146));
            qC(574.f, 376.f, 14.f, sf::Color(40, 74, 146));
            qR(560.f, 376.f, 28.f, 64.f, sf::Color(40, 74, 146));
            qR(366.f, 432.f, 28.f, 8.f, sf::Color(30, 58, 120));
            qR(560.f, 432.f, 28.f, 8.f, sf::Color(30, 58, 120));
            // coussins decoratifs (orange, jaune, creme a motif bleu)
            qR(402.f, 372.f, 44.f, 42.f, sf::Color(236, 140, 50), -10.f);
            qP({ { 428.f, 380.f }, { 440.f, 394.f }, { 428.f, 408.f }, { 416.f, 394.f } }, sf::Color(250, 205, 70));
            qR(532.f, 380.f, 40.f, 40.f, sf::Color(250, 205, 70), 8.f);
            qP({ { 552.f, 388.f }, { 562.f, 400.f }, { 552.f, 412.f }, { 542.f, 400.f } }, sf::Color(236, 140, 50));
            qR(486.f, 384.f, 40.f, 38.f, sf::Color(250, 242, 224));
            qP({ { 506.f, 390.f }, { 516.f, 403.f }, { 506.f, 416.f }, { 496.f, 403.f } }, sf::Color(45, 85, 175));
            qP({ { 506.f, 396.f }, { 511.f, 403.f }, { 506.f, 410.f }, { 501.f, 403.f } }, sf::Color(236, 140, 50));

            // ================= 10. LAMPADAIRE (lampe 1) =================
            {
                const float b = lampeLum[0];
                qC(606.f, 443.f, 18.f, sf::Color(0, 0, 0, 40), 1.f, 0.16f);
                qC(606.f, 440.f, 16.f, sf::Color(70, 70, 78), 1.f, 0.28f);
                qR(603.f, 292.f, 6.f, 148.f, sf::Color(196, 150, 60));
                qR(603.f, 292.f, 2.f, 148.f, sf::Color(236, 196, 110));
                const sf::Color abat = dawMix(sf::Color(218, 202, 170), sf::Color(252, 196, 96), b);
                dawPoly({ { 590.f, 232.f }, { 622.f, 232.f }, { 640.f, 292.f }, { 572.f, 292.f } }, abat);
                dawPoly({ { 590.f, 232.f }, { 622.f, 232.f }, { 625.f, 246.f }, { 587.f, 246.f } }, dawMix(sf::Color(232, 216, 186), sf::Color(255, 222, 130), b));
                qR(572.f, 289.f, 68.f, 4.f, sf::Color(196, 150, 60));
                for (int r = 0; r < 3; r++)                                     // abat-jour ajoure
                    for (int c = 0; c <= 5 - r; c++)
                        qC(588.f + r * 3.f + c * 11.f, 258.f + r * 11.f, 1.8f, dawMix(sf::Color(236, 224, 196), sf::Color(255, 244, 200), b));
                qC(606.f, 229.f, 3.f, sf::Color(196, 150, 60));
            }

            // ================= 11. TABLE DE CHEVET + LAMPE (lampe 2) =================
            {
                const float b = lampeLum[1];
                qC(874.f, 443.f, 30.f, sf::Color(0, 0, 0, 40), 1.f, 0.1f);
                qR(846.f, 394.f, 56.f, 7.f, sf::Color(150, 104, 66));
                qR(846.f, 394.f, 56.f, 2.f, sf::Color(196, 150, 104));
                qR(850.f, 401.f, 5.f, 40.f, sf::Color(112, 76, 50));
                qR(893.f, 401.f, 5.f, 40.f, sf::Color(112, 76, 50));
                qR(852.f, 426.f, 44.f, 4.f, sf::Color(130, 90, 58));
                qC(874.f, 392.f, 9.f, sf::Color(200, 150, 60), 1.f, 0.4f);
                qR(872.f, 372.f, 4.f, 20.f, sf::Color(200, 150, 60));
                dawPoly({ { 862.f, 342.f }, { 886.f, 342.f }, { 898.f, 374.f }, { 850.f, 374.f } }, dawMix(sf::Color(222, 206, 176), sf::Color(252, 202, 100), b));
                qR(850.f, 371.f, 48.f, 3.f, sf::Color(200, 150, 60));
                for (int c = 0; c < 4; c++)
                    qC(861.f + c * 8.f, 358.f, 1.5f, dawMix(sf::Color(236, 224, 196), sf::Color(255, 244, 200), b));
            }

            // ================= 12. CHARGEUR (sur la prise, puis pose par terre) =================
            {
                const float u = dawChargeurDebranche ? dawEase(dawProg(now, dawChargeurT, 0.7f)) : 0.f;
                const sf::Vector2f centre(dawLerp(948.f, 918.f, u), dawLerp(414.f, 466.f, u) - 6.f * std::sin(u * DAW_PI));
                sf::Transform tf;
                tf.translate(centre);
                tf.rotate(sf::degrees(dawLerp(0.f, -78.f, u)));
                const sf::Vector2f attache = tf.transformPoint({ 0.f, 15.f });
                const sf::Vector2f bout(dawLerp(930.f, 886.f, u), dawLerp(480.f, 484.f, u));
                // cable (visible dans les deux cas) : un connecteur libre, aucun telephone
                const std::vector<sf::Vector2f> cab = dawBezier(attache, attache + sf::Vector2f(2.f, 22.f), bout + sf::Vector2f(26.f, -6.f), bout, 22);
                dawFil(cab, 5.f, sf::Color(40, 40, 48));
                dawFil(cab, 1.6f, sf::Color(120, 120, 132));
                dawRect(bout.x - 11.f, bout.y - 4.f, 12.f, 8.f, sf::Color(70, 72, 82));       // connecteur USB-C
                dawRect(bout.x - 14.f, bout.y - 2.f, 4.f, 4.f, sf::Color(176, 180, 190));
                // broches visibles seulement une fois sorti de la prise
                if (u > 0.2f)
                {
                    dawRect(-5.f, -19.f, 2.f, 5.f, sf::Color(190, 194, 202), tf);
                    dawRect(3.f, -19.f, 2.f, 5.f, sf::Color(190, 194, 202), tf);
                }
                dawRect(-12.f, -15.f, 24.f, 30.f, sf::Color(0, 0, 0, 35), tf);
                dawRect(-11.f, -15.f, 22.f, 30.f, sf::Color(246, 246, 249), tf);
                dawRect(-11.f, -15.f, 22.f, 4.f, sf::Color(255, 255, 255), tf);
                dawRect(-11.f, 9.f, 22.f, 6.f, sf::Color(218, 220, 228), tf);
                dawRect(-11.f, -15.f, 3.f, 30.f, sf::Color(228, 230, 238), tf);
                // voyant bleu : allume seulement tant que le chargeur est branche
                dawCerc({ 0.f, -7.f }, 2.4f, dawChargeurDebranche ? sf::Color(150, 154, 164) : sf::Color(90, 170, 255), tf);
                if (!dawChargeurDebranche)
                    dawLueur(centre + sf::Vector2f(0.f, -7.f), 14.f, sf::Color(60, 130, 255, 26), 1.f);
            }

            // ================= 13. CABLES AU SOL =================
            // cordon de la lampe : passe sous le pied de la table basse
            {
                const std::vector<sf::Vector2f> c1 = dawBezier({ 606.f, 446.f }, { 622.f, 482.f }, { 606.f, 546.f }, { 627.f, 588.f }, 26);
                const std::vector<sf::Vector2f> c2 = dawBezier({ 627.f, 588.f }, { 636.f, 602.f }, { 660.f, 612.f }, { 690.f, 614.f }, 14);
                dawFil(c1, 5.f, sf::Color(48, 46, 54));
                dawFil(c2, 5.f, sf::Color(48, 46, 54));
                dawFil(c1, 1.4f, sf::Color(110, 108, 120));
                dawFil(c2, 1.4f, sf::Color(110, 108, 120));
                if (!dawTableLiberee)
                {
                    // le cable est aplati sous le pied : renflements de chaque cote
                    qC(627.f, 589.f, 9.f, sf::Color(28, 26, 32), 1.f, 0.4f);
                    qC(616.f, 586.f, 4.f, sf::Color(48, 46, 54));
                    qC(639.f, 592.f, 4.f, sf::Color(48, 46, 54));
                    qR(619.f, 590.f, 16.f, 1.6f, sf::Color(150, 148, 160, 160));
                }
            }
            // multiprise
            qR(690.f, 609.f, 54.f, 16.f, sf::Color(0, 0, 0, 40));
            qR(688.f, 606.f, 54.f, 16.f, sf::Color(238, 238, 242));
            qR(688.f, 606.f, 54.f, 3.f, sf::Color(255, 255, 255));
            for (int i = 0; i < 3; i++)
                qR(696.f + i * 13.f, 611.f, 9.f, 7.f, sf::Color(70, 66, 70));
            qR(733.f, 609.f, 6.f, 10.f, sf::Color(236, 140, 50));
            // rallonge a cote : jaquette arrachee, fils visibles -> cable neuf une fois repare
            if (dawCableSecurise)
            {
                const std::vector<sf::Vector2f> neuf = { { 742.f, 614.f }, { 770.f, 617.f }, { 804.f, 613.f }, { 842.f, 608.f },
                    { 880.f, 602.f }, { 920.f, 596.f }, { 960.f, 590.f }, { 1002.f, 583.f } };
                dawFil(neuf, 7.f, sf::Color(120, 122, 130));
                dawFil(neuf, 4.6f, sf::Color(236, 238, 244));
                dawFil(neuf, 1.2f, sf::Color(255, 255, 255));
                const float u = dawProg(now, dawCableT, 0.9f);
                if (u < 1.f)
                {
                    qRing(823.f, 611.f, 8.f + 22.f * u, 2.f, sf::Color(250, 205, 70, alpha(200.f * (1.f - u))));
                    for (int i = 0; i < 4; i++)
                    {
                        const float an = i * DAW_PI / 2.f + DAW_PI / 4.f;
                        qC(823.f + (8.f + 22.f * u) * std::cos(an), 611.f + (8.f + 22.f * u) * std::sin(an), 2.6f * (1.f - u),
                            sf::Color(255, 240, 160, alpha(255.f * (1.f - u))), 1.f, 1.f, 4);
                    }
                }
            }
            else
            {
                const std::vector<sf::Vector2f> a = { { 742.f, 614.f }, { 770.f, 617.f }, { 804.f, 613.f } };
                const std::vector<sf::Vector2f> b = { { 842.f, 608.f }, { 880.f, 602.f }, { 920.f, 596.f }, { 960.f, 590.f }, { 1002.f, 583.f } };
                dawFil(a, 7.f, sf::Color(120, 122, 130));
                dawFil(b, 7.f, sf::Color(120, 122, 130));
                dawFil(a, 4.6f, sf::Color(214, 216, 222));
                dawFil(b, 4.6f, sf::Color(214, 216, 222));
                dawPoly({ { 800.f, 609.f }, { 808.f, 611.f }, { 805.f, 613.f }, { 809.f, 616.f }, { 800.f, 617.f } }, sf::Color(214, 216, 222));
                dawPoly({ { 846.f, 604.f }, { 838.f, 606.f }, { 841.f, 608.f }, { 837.f, 611.f }, { 846.f, 612.f } }, sf::Color(214, 216, 222));
                dawFil({ { 804.f, 613.f }, { 814.f, 605.f }, { 826.f, 603.f }, { 840.f, 608.f } }, 3.f, sf::Color(138, 84, 44));
                dawFil({ { 804.f, 614.f }, { 815.f, 621.f }, { 829.f, 620.f }, { 840.f, 609.f } }, 3.f, sf::Color(40, 92, 206));
                dawFil({ { 806.f, 613.f }, { 819.f, 611.f }, { 826.f, 613.f }, { 837.f, 610.f } }, 1.8f, sf::Color(236, 152, 62));
                for (int i = 0; i < 4; i++)
                {
                    dawSeg({ 806.f, 613.f }, { 799.f - i * 1.f, 607.f + i * 3.f }, 1.2f, sf::Color(240, 164, 70));
                    dawSeg({ 838.f, 610.f }, { 846.f + i * 1.f, 616.f - i * 3.f }, 1.2f, sf::Color(240, 164, 70));
                }
            }

            // ================= 14. TABLE BASSE (glisse quand on libere le cable) =================
            {
                sf::Transform tf;
                tf.translate({ dx, 0.f });
                dawCerc({ 546.f, 592.f }, 98.f, sf::Color(0, 0, 0, 40), tf, 1.f, 0.07f);
                // pieds arriere (plus courts : plus loin)
                dawRect(482.f, 540.f, 8.f, 26.f, sf::Color(98, 64, 40), tf);
                dawRect(600.f, 540.f, 8.f, 26.f, sf::Color(98, 64, 40), tf);
                // plateau
                dawPoly({ { 474.f, 514.f }, { 612.f, 514.f }, { 636.f, 542.f }, { 452.f, 542.f } }, sf::Color(188, 138, 90), tf);
                dawPoly({ { 474.f, 514.f }, { 612.f, 514.f }, { 614.f, 518.f }, { 472.f, 518.f } }, sf::Color(214, 168, 118), tf);
                dawPoly({ { 452.f, 542.f }, { 636.f, 542.f }, { 634.f, 553.f }, { 454.f, 553.f } }, sf::Color(122, 84, 54), tf);
                // pieds avant
                dawRect(457.f, 553.f, 10.f, 39.f, sf::Color(104, 68, 44), tf);
                dawRect(622.f, 553.f, 10.f, 39.f, sf::Color(104, 68, 44), tf);
                dawRect(455.f, 590.f, 14.f, 4.f, sf::Color(70, 46, 30), tf);
                dawRect(620.f, 590.f, 14.f, 4.f, sf::Color(70, 46, 30), tf);
                // plateau de the en cuivre, theiere et verres
                dawCerc({ 544.f, 527.f }, 44.f, sf::Color(170, 98, 40), tf, 1.f, 0.26f);
                dawCerc({ 544.f, 526.f }, 40.f, sf::Color(226, 150, 70), tf, 1.f, 0.24f);
                dawCerc({ 544.f, 526.f }, 28.f, sf::Color(204, 128, 56), tf, 1.f, 0.22f);
                dawCerc({ 528.f, 518.f }, 11.f, sf::Color(240, 164, 76), tf, 1.f, 1.f);
                dawRect(518.f, 524.f, 20.f, 6.f, sf::Color(200, 120, 50), tf);
                dawPoly({ { 538.f, 514.f }, { 552.f, 505.f }, { 555.f, 508.f }, { 541.f, 520.f } }, sf::Color(240, 164, 76), tf);
                dawRect(524.f, 504.f, 8.f, 3.f, sf::Color(250, 205, 70), tf);
                dawCerc({ 528.f, 503.f }, 2.4f, sf::Color(250, 205, 70), tf);
                dawRect(565.f, 518.f, 8.f, 12.f, sf::Color(246, 190, 90, 230), tf);
                dawRect(565.f, 518.f, 8.f, 2.f, sf::Color(236, 140, 50), tf);
                dawRect(578.f, 521.f, 8.f, 12.f, sf::Color(246, 190, 90, 230), tf);
                dawRect(578.f, 521.f, 8.f, 2.f, sf::Color(236, 140, 50), tf);
            }

            // ================= 15. PLANCHE A REPASSER + SUPPORT + FER =================
            {
                // ombre et pieds en X
                qC(166.f, 600.f, 120.f, sf::Color(0, 0, 0, 34), 1.f, 0.05f);
                dawSeg({ 112.f, 537.f }, { 204.f, 598.f }, 4.f, sf::Color(150, 156, 168));
                dawSeg({ 204.f, 537.f }, { 112.f, 598.f }, 4.f, sf::Color(150, 156, 168));
                dawSeg({ 110.f, 598.f }, { 124.f, 598.f }, 4.f, sf::Color(70, 74, 84));
                dawSeg({ 192.f, 598.f }, { 206.f, 598.f }, 4.f, sf::Color(70, 74, 84));
                dawSeg({ 158.f, 566.f }, { 160.f, 566.f }, 5.f, sf::Color(120, 126, 138));
                // plateau
                dawPoly({ { 40.f, 524.f }, { 70.f, 508.f }, { 268.f, 508.f }, { 296.f, 516.f }, { 296.f, 530.f }, { 268.f, 538.f }, { 70.f, 538.f } },
                    sf::Color(120, 130, 150));
                dawPoly({ { 44.f, 524.f }, { 72.f, 510.f }, { 266.f, 510.f }, { 292.f, 517.f }, { 292.f, 529.f }, { 266.f, 535.f }, { 72.f, 535.f } },
                    sf::Color(176, 196, 226));
                dawPoly({ { 72.f, 510.f }, { 266.f, 510.f }, { 292.f, 517.f }, { 50.f, 517.f } }, sf::Color(204, 220, 242));
                for (int i = 0; i < 9; i++)                                     // motifs orange du tissu
                    qC(86.f + i * 21.f, 524.f, 2.2f, sf::Color(236, 140, 50), 1.f, 1.f, 4);
                // support (repose-fer) isole de la chaleur
                qR(246.f, 514.f, 46.f, 3.f, sf::Color(0, 0, 0, 30));
                dawPoly({ { 244.f, 513.f }, { 292.f, 513.f }, { 286.f, 501.f }, { 250.f, 501.f } }, sf::Color(112, 118, 132));
                dawPoly({ { 250.f, 501.f }, { 286.f, 501.f }, { 284.f, 498.f }, { 252.f, 498.f } }, sf::Color(236, 140, 50));
                for (int i = 0; i < 4; i++)
                    qR(254.f + i * 8.f, 503.f, 2.f, 8.f, sf::Color(80, 86, 100));

                // ---- le fer ----
                const float u = (dawFerEtape >= 1) ? dawEase(dawProg(now, dawFerT1, 0.7f)) : 0.f;
                const sf::Vector2f pivot(dawLerp(168.f, 251.f, u), dawLerp(514.f, 450.f, u) - 12.f * std::sin(u * DAW_PI));
                sf::Transform tf;
                tf.translate(pivot);
                tf.rotate(sf::degrees(90.f * u));
                const bool chaud = (dawFerEtape < 2);

                // cable : de l'arriere du fer jusqu'a la prise (ou jusqu'a la prise tombee, apres debranchement)
                const sf::Vector2f depart = tf.transformPoint({ 48.f, -14.f });
                const float v = (dawFerEtape >= 2) ? dawEase(dawProg(now, dawFerT2, 0.7f)) : 0.f;
                const sf::Vector2f fiche(dawLerp(340.f, 312.f, v), dawLerp(414.f, 472.f, v));
                const std::vector<sf::Vector2f> cab = dawBezier(depart, depart + sf::Vector2f(34.f, 10.f),
                    fiche + sf::Vector2f(dawLerp(-10.f, 14.f, v), dawLerp(40.f, -8.f, v)), fiche, 24);
                dawFil(cab, 5.f, sf::Color(58, 56, 64));
                dawFil(cab, 1.4f, sf::Color(124, 122, 134));
                // fiche (dans la prise, puis par terre)
                {
                    sf::Transform tp;
                    tp.translate(fiche);
                    tp.rotate(sf::degrees(dawLerp(0.f, 60.f, v)));
                    dawRect(-6.f, -2.f, 12.f, 16.f, sf::Color(64, 68, 80), tp);
                    dawRect(-6.f, -2.f, 12.f, 3.f, sf::Color(96, 100, 114), tp);
                    if (v > 0.1f)
                    {
                        dawRect(-4.f, -8.f, 2.f, 6.f, sf::Color(196, 200, 208), tp);
                        dawRect(2.f, -8.f, 2.f, 6.f, sf::Color(196, 200, 208), tp);
                    }
                }

                // corps du fer (repere local : pivot au centre-bas de la semelle, nez a gauche)
                dawPoly({ { -52.f, 0.f }, { 48.f, 0.f }, { 48.f, -6.f }, { -46.f, -6.f } }, sf::Color(192, 198, 208), tf);               // semelle
                dawPoly({ { -50.f, -1.f }, { 46.f, -1.f }, { 46.f, -2.f }, { -49.f, -2.f } }, sf::Color(232, 236, 242), tf);
                dawPoly({ { -44.f, -6.f }, { 46.f, -6.f }, { 48.f, -26.f }, { 30.f, -34.f }, { -14.f, -34.f }, { -36.f, -22.f } },
                    sf::Color(45, 85, 175), tf);                                                                                           // coque bleue
                dawPoly({ { -36.f, -22.f }, { -14.f, -34.f }, { 30.f, -34.f }, { 26.f, -28.f }, { -12.f, -28.f }, { -32.f, -18.f } },
                    sf::Color(86, 128, 208), tf);                                                                                           // dessus clair
                dawRect(-38.f, -17.f, 80.f, 4.f, sf::Color(236, 140, 50), tf);                                                             // filet orange
                // poignee orange
                dawRect(-12.f, -54.f, 7.f, 21.f, sf::Color(236, 140, 50), tf);
                dawRect(24.f, -54.f, 7.f, 21.f, sf::Color(236, 140, 50), tf);
                dawRect(-12.f, -56.f, 43.f, 8.f, sf::Color(250, 160, 70), tf);
                // molette et voyant
                dawCerc({ -28.f, -26.f }, 5.f, sf::Color(250, 205, 70), tf);
                dawRect(-28.5f, -30.f, 1.6f, 5.f, sf::Color(60, 50, 40), tf);
                const bool voyantAllume = chaud;
                dawCerc({ 10.f, -26.f }, 3.8f, voyantAllume ? sf::Color(240, 56, 40) : sf::Color(96, 84, 84), tf);
                if (voyantAllume)
                {
                    const sf::Vector2f pv = tf.transformPoint({ 10.f, -26.f });
                    dawLueur(pv, 26.f, sf::Color(255, 70, 40, 34), 0.8f + 0.2f * std::sin(tps * 6.f));
                }
                // chaleur qui monte tant que le fer est allume
                if (chaud)
                {
                    const float hx = dawLerp(168.f, 270.f, u);
                    const float hy = dawLerp(448.f, 392.f, u);
                    for (int i = 0; i < 3; i++)
                    {
                        std::vector<sf::Vector2f> onde;
                        for (int s = 0; s <= 5; s++)
                            onde.push_back({ hx - 16.f + i * 16.f + 4.f * std::sin(tps * 3.f + s * 0.9f + i), hy - s * 5.f });
                        dawFil(onde, 1.8f, sf::Color(255, 150, 70, alpha(70.f + 40.f * std::sin(tps * 4.f + i))));
                    }
                }
            }

            // ================= 16. LUEURS : lampes, television, clim =================
            // soleil du matin qui entre par la fenetre
            dawLueur({ 176.f, 240.f }, 150.f, sf::Color(255, 220, 140, 10), 1.f);
            dawLueur({ 606.f, 262.f }, 120.f, sf::Color(255, 180, 70, 20), lampeLum[0]);
            dawLueur({ 874.f, 358.f }, 84.f, sf::Color(255, 180, 70, 22), lampeLum[1]);
            dawLueur({ 741.f, 328.f }, 140.f, sf::Color(110, 170, 255, 12), tvLum);
            // air froid de la clim : vers le bas, et vers la fenetre quand elle est ouverte
            if (climLum > 0.02f)
            {
                for (int k = 0; k < 5; k++)
                {
                    std::vector<sf::Vector2f> flux;
                    for (int s = 0; s <= 8; s++)
                        flux.push_back({ 424.f + k * 28.f + 6.f * std::sin(tps * 2.f + s * 0.8f + k), 222.f + s * 9.f });
                    dawFil(flux, 2.f, sf::Color(130, 196, 246, alpha((60.f + 30.f * std::sin(tps * 2.5f + k)) * climLum)));
                }
                if (dawClim == 0)
                {
                    for (int i = 0; i < 3; i++)
                    {
                        const float x = 394.f - std::fmod(tps * 38.f + i * 38.f, 112.f);
                        const float y = 240.f + i * 10.f;
                        const std::uint8_t aa = alpha(190.f * std::min(1.f, (x - 282.f) / 30.f));
                        dawSeg({ x + 7.f, y - 7.f }, { x, y }, 2.6f, sf::Color(80, 160, 230, aa));
                        dawSeg({ x, y }, { x + 7.f, y + 7.f }, 2.6f, sf::Color(80, 160, 230, aa));
                    }
                }
            }
        };

    // ------------------------------------------------------------------------
    // DAW : interface (badges, survol, selection, panneau d'actions, messages, HUD)
    // ------------------------------------------------------------------------
    auto dawDessinerUi = [&](float tps, sf::Vector2f pointeur)
        {
            const float now = tps;

            // ---- petits badges bleus "valide" sur les objets resolus ----
            for (int i = 0; i < DAW_NB; i++)
            {
                if (!dawResolue[i])
                    continue;
                const sf::Vector2f p = dawBadge[i];
                qC(p.x + 1.f, p.y + 2.f, 10.f, sf::Color(0, 0, 0, 50));
                qC(p.x, p.y, 10.f, sf::Color(45, 85, 175));
                qRing(p.x, p.y, 10.f, 1.6f, sf::Color(255, 255, 255));
                dawSeg({ p.x - 4.5f, p.y + 0.5f }, { p.x - 1.2f, p.y + 4.f }, 2.4f, sf::Color(255, 255, 255));
                dawSeg({ p.x - 1.2f, p.y + 4.f }, { p.x + 5.f, p.y - 4.f }, 2.4f, sf::Color(255, 255, 255));
            }

            // ---- survol : un objet a corriger s'eclaire discretement ----
            DawPanneau pan;
            const bool panneauOuvert = (dawSel >= 0 && !dawTermine);
            if (panneauOuvert)
                pan = dawPanneauLayout(now);

            if (!dawTermine && pointeur.y >= 64.f && !(panneauOuvert && pan.contient(pointeur)))
            {
                const std::vector<DawZone> zones = dawZones(now);
                const int idx = dawZoneEn(pointeur, now);
                if (idx >= 0)
                {
                    const DawZone& z = zones[static_cast<std::size_t>(idx)];
                    const bool actif = !z.estResolue(dawResolue) && !z.estLampeEteinte(dawLampeAllumee);
                    const bool estSel = panneauOuvert && z.estCible(dawSel, dawSelElem);
                    if (actif && !estSel)
                        z.mettreEnEvidence([&](const sf::FloatRect& r)
                            { dawCoins(r, sf::Color(255, 255, 255, 170), 2.f, 14.f); });
                }
            }

            // ---- objet selectionne : coins dores qui pulsent ----
            if (panneauOuvert)
            {
                dawZoneSel(now).mettreEnEvidence([&](const sf::FloatRect& r)
                    { dawCoins(r, sf::Color(255, 196, 60, alpha(200.f + 55.f * std::sin(tps * 6.f))), 3.f, 26.f); });
            }

            // ---- "+100" qui monte apres une validation ----
            for (std::size_t i = 0; i < dawFlottants.size();)
            {
                // MODIF : le "+100" gere sa propre animation
                if (dawFlottants[i].estTermine(now))
                {
                    dawFlottants.erase(dawFlottants.begin() + static_cast<std::ptrdiff_t>(i));
                    continue;
                }
                dawFlottants[i].animer(now, [&](sf::Vector2f depart, float p)
                    {
                        const sf::Vector2f pos(depart.x, depart.y - 18.f - 34.f * dawEase(p));
                        const std::uint8_t aa = alpha(255.f * (1.f - p * p));
                        dawTexte(L"+100", 24, pos + sf::Vector2f(1.5f, 1.5f), sf::Color(20, 30, 60, aa), true, 1);
                        dawTexte(L"+100", 24, pos, sf::Color(255, 205, 70, aa), true, 1);
                    });
                i++;
            }

            // ---- message court en bas (ne cache aucun danger : y >= 612) ----
            if (!dawTermine && !dawMsgTexte.empty() && now < dawMsgFin)
            {
                const float fondu = std::clamp((dawMsgFin - now) / 0.4f, 0.f, 1.f);
                const std::uint8_t aa = alpha(240.f * fondu);
                sf::Text mesure(font, dawMsgTexte, 17);
                mesure.setStyle(sf::Text::Bold);
                const float w = std::clamp(mesure.getLocalBounds().size.x + 78.f, 320.f, 900.f);
                const float x = 500.f - w / 2.f;
                sf::Color barre = sf::Color(210, 225, 245);
                if (dawMsgType == 1) barre = sf::Color(90, 170, 235);
                else if (dawMsgType == 2) barre = sf::Color(255, 150, 60);
                else if (dawMsgType == 3) barre = sf::Color(230, 64, 64);
                qR(x + 3.f, 616.f, w, 30.f, sf::Color(0, 0, 0, alpha(70.f * fondu)));
                qR(x, 612.f, w, 32.f, sf::Color(16, 30, 62, aa));
                qR(x, 612.f, 5.f, 32.f, sf::Color(barre.r, barre.g, barre.b, aa));
                qR(x, 612.f, w, 2.f, sf::Color(240, 200, 90, alpha(200.f * fondu)));
                qC(x + 24.f, 628.f, 10.f, sf::Color(barre.r, barre.g, barre.b, aa));
                if (dawMsgType == 1)
                {
                    dawSeg({ x + 19.5f, 628.5f }, { x + 22.5f, 632.f }, 2.4f, sf::Color(16, 30, 62, aa));
                    dawSeg({ x + 22.5f, 632.f }, { x + 29.f, 624.f }, 2.4f, sf::Color(16, 30, 62, aa));
                }
                else
                {
                    dawTexte(L"!", 15, { x + 24.f, 627.f }, sf::Color(16, 30, 62, aa), true, 1);
                }
                dawTexte(dawMsgTexte, 17, { x + 44.f, 628.f }, sf::Color(255, 255, 255, aa), true, 3);
            }

            // ---- panneau d'action (uniquement les actions de l'objet choisi) ----
            if (panneauOuvert)
            {
                // MODIF : le panneau fournit son cadre a la fonction de dessin
                pan.dessinerCadre([&](float x, float y, float w, float h)
                    {
                        qR(x + 4.f, y + 5.f, w, h, sf::Color(0, 0, 0, 80));
                        qR(x, y, w, h, sf::Color(18, 34, 66, 246));
                        qR(x, y, w, 2.f, sf::Color(240, 200, 90));
                        qR(x, y + h - 2.f, w, 2.f, sf::Color(240, 200, 90));
                        qR(x, y, 2.f, h, sf::Color(240, 200, 90));
                        qR(x + w - 2.f, y, 2.f, h, sf::Color(240, 200, 90));
                        qR(x, y, 6.f, h, sf::Color(255, 140, 40));
                        dawTexte(dawNomObjet[dawSel], 15, { x + 18.f, y + 12.f }, sf::Color(255, 215, 90), true, 0);

                        // description (lignes separees par \n)
                        {
                            const std::wstring desc = dawDescription[dawSel];
                            std::size_t debut = 0;
                            int ligne = 0;
                            while (debut <= desc.size())
                            {
                                std::size_t fin = desc.find(L'\n', debut);
                                if (fin == std::wstring::npos)
                                    fin = desc.size();
                                dawTexte(desc.substr(debut, fin - debut), 13, { x + 18.f, y + 42.f + ligne * 17.f },
                                    sf::Color(222, 230, 244), false, 0);
                                ligne++;
                                debut = fin + 1;
                            }
                        }
                    });

                // MODIF : le panneau parcourt lui-meme ses boutons
                pan.dessinerBoutons([&](std::size_t i, const sf::FloatRect& b, int slot)
                    {
                        const bool survol = b.contains(pointeur);
                        const sf::Color base = survol ? sf::Color(236, 140, 60) : sf::Color(52, 92, 170);
                        qR(b.position.x + 2.f, b.position.y + 3.f, b.size.x, b.size.y, sf::Color(0, 0, 0, 70));
                        qR(b.position.x, b.position.y, b.size.x, b.size.y, base);
                        qR(b.position.x, b.position.y, b.size.x, 12.f, sf::Color(255, 255, 255, 36));
                        qR(b.position.x, b.position.y, b.size.x, 1.5f, sf::Color(240, 200, 90, 200));
                        qC(b.position.x + 16.f, b.position.y + 15.f, 9.f, sf::Color(18, 34, 66, 200));
                        dawTexte(std::to_wstring(i + 1), 12, { b.position.x + 16.f, b.position.y + 14.f }, sf::Color(255, 215, 90), true, 1);
                        dawTexte(dawLibelle[dawSel][slot], 14, { b.position.x + 32.f, b.position.y + 15.f },
                            sf::Color::White, true, 3);
                    });
            }

            // ---- HUD : DAW / PROTEGEONS NOTRE MAISON / SCORE / SITUATIONS / BARRE ----
            dawBarre += (static_cast<float>(dawNbResolues) / static_cast<float>(DAW_NB) - dawBarre) * 0.12f;
            qR(0.f, 0.f, 1000.f, 62.f, sf::Color(16, 30, 62, 232));
            qR(0.f, 60.f, 1000.f, 2.f, sf::Color(240, 200, 90, 210));
            qR(124.f, 8.f, 4.f, 46.f, sf::Color(255, 140, 40));
            dawTexte(L"Mission \u00C9nergie", 26, { 138.f, 7.f }, sf::Color(255, 215, 90), true, 0);
            dawTexte(L"PROT\u00C9GEONS NOTRE MAISON", 13, { 138.f, 39.f }, sf::Color(214, 226, 246), false, 0);
            dawTexte(L"SCORE : " + std::to_wstring(dawScore), 19, { 400.f, 6.f }, sf::Color(255, 255, 255), true, 0);
            dawTexte(L"SITUATIONS R\u00C9SOLUES : " + std::to_wstring(dawNbResolues) + L"/" + std::to_wstring(DAW_NB),
                19, { 984.f, 6.f }, sf::Color(255, 255, 255), true, 2);
            qR(400.f, 38.f, 584.f, 10.f, sf::Color(44, 62, 104));
            qR(400.f, 38.f, 584.f * dawBarre, 10.f, sf::Color(236, 140, 50));
            qR(400.f, 38.f, 584.f * dawBarre, 4.f, sf::Color(250, 205, 70));
            for (int i = 1; i < DAW_NB; i++)
                qR(400.f + 584.f * static_cast<float>(i) / static_cast<float>(DAW_NB) - 1.f, 38.f, 2.f, 10.f, sf::Color(16, 30, 62));
            qR(400.f, 38.f, 584.f, 1.5f, sf::Color(240, 200, 90, 160));
            qR(400.f, 46.5f, 584.f, 1.5f, sf::Color(240, 200, 90, 160));
        };

    // Dessin complet de DAW (salon + interface)
    auto dessinerDaw = [&](float tps)
        {
            const sf::Vector2f pointeur =
                window.mapPixelToCoords(sf::Mouse::getPosition(window), window.getDefaultView());
            dawDessinerSalon(tps);
            dawDessinerUi(tps, pointeur);
        };

    // ========================================================================
    // NQIYA : CHAMBRE ISOMETRIQUE 2.5D - NETTOYAGE ET ORGANISATION (6 MISSIONS)
    //
    //   Le joueur n'a qu'UN outil : la main existante (Joueur). Elle est mise a
    //   jour et dessinee par la boucle principale, comme dans les autres stages.
    //   Ici on ne fait que :
    //     - dessiner la chambre en projection isometrique 2:1 (maillages de
    //       triangles, tout est dessine en code, aucune image externe) ;
    //     - reagir au clic gauche (nqClic) : ramasser / deposer / ouvrir ;
    //     - reagir au bouton maintenu + deplacement (nqMettreAJour) : frotter
    //       (poussiere), sans aucun outil visible.
    //
    //   Monde : x = vers le bas-droite, y = vers le bas-gauche (en tuiles),
    //           z = hauteur en pixels. Coin du fond de la chambre = (0, 0).
    //   Mur gauche = plan x = 0, mur droit = plan y = 0. Chambre = 8 x 8 tuiles.
    //   Ecran = ( OX + (x - y) * TW , OY + (x + y) * TH - z ).
    // ========================================================================
    const float NQ_TW = 36.f;     // demi-largeur d'une tuile a l'ecran
    const float NQ_TH = 18.f;     // demi-hauteur d'une tuile a l'ecran
    const float NQ_OX = 500.f;    // x ecran du coin du fond
    const float NQ_OY = 262.f;    // y ecran du coin du fond
    const float NQ_HM = 165.f;    // hauteur des murs (pixels)
    const int NQ_NB_MISSIONS = 6;
    // Zoom de la scene (la chambre remplit mieux l'ecran) : x' = PIV + DEC + ZOOM * (x - PIV)
    const float NQ_ZOOM = 1.16f;
    const float NQ_PX = 500.f, NQ_PY = 112.f;   // point fixe du zoom
    const float NQ_DX = -12.f, NQ_DY = 0.f;     // decalage apres zoom

    std::vector<NqObj> nqObjs;
    std::vector<NqZone> nqZones;
    std::vector<NqDest> nqDests;
    std::vector<NqPart> nqParts;
    std::vector<NqFlot> nqFlots;
    std::vector<sf::Vector2f> nqPolyFenetre;

    int nqTenu = -1;                       // indice de l'objet tenu par la main (-1 = main libre)
    int nqMissionCourante = 0;             // derniere mission travaillee
    bool nqFenetreOuverte = false;
    float nqFenetreT0 = -100.f;
    bool nqToutFini = false;               // les 6 missions sont terminees
    float nqToutFiniT = 0.f;
    float nqTempsFin = 0.f;
    bool stageTermine = false;             // l'ecran de victoire est affiche
    sf::String nqMsg;                      // message de retour (bas de l'ecran)
    int nqMsgType = 0;                     // 1 reussite, 2 erreur, 3 information
    float nqMsgT0 = -100.f;
    bool nqMissionFinie[NQ_NB_MISSIONS] = {};
    float nqMissionFinieT[NQ_NB_MISSIONS] = {};
    sf::Vector2f nqPointeur, nqPointeurPrec;   // position ecran de la main
    sf::Vector2f nqPointeurM;                  // meme position, dans le repere de la scene (avant zoom)
    float nqTemps = 0.f;
    unsigned int nqGraine = 12345u;

    sf::VertexArray nqMesh(sf::PrimitiveType::Triangles);
    sf::VertexArray nqMeshTenu(sf::PrimitiveType::Triangles);
    sf::VertexArray* nqCible = &nqMesh;    // maillage en cours d'ecriture

    // Textes (accents ecrits en UTF-8 dans la source d'origine, convertis en \u pour la compilation)
    const wchar_t* NQ_TITRE[NQ_NB_MISSIONS] = {
        L"Ramasser les d\u00E9chets", L"Ramasser les verres", L"Ranger le bureau",
        L"Ranger les v\u00EAtements", L"A\u00E9rer la chambre", L"Faire le lit" };
    const wchar_t* NQ_COURT[NQ_NB_MISSIONS] = {
        L"D\u00E9chets", L"Verres", L"Bureau", L"V\u00EAtements", L"A\u00E9ration", L"Lit" };
    const wchar_t* NQ_OBJECTIF[NQ_NB_MISSIONS] = {
        L"Ramasse les papiers, emballages et bouteilles, puis jette-les dans la poubelle.",
        L"Prends les verres et les tasses et pose-les sur le plateau.",
        L"Range les livres, les cahiers et les fournitures.",
        L"V\u00EAtements propres dans l'armoire, v\u00EAtements sales dans le panier \u00E0 linge.",
        L"Clique sur la fen\u00EAtre pour renouveler l'air de la chambre.",
        L"Arrange les oreillers, puis replace la couverture." };
    const wchar_t* NQ_CONSEIL[NQ_NB_MISSIONS] = {
        L"Les d\u00E9chets au sol attirent insectes et microbes : la poubelle, c'est la bonne place !",
        L"Des verres qui tra\u00EEnent attirent insectes et bact\u00E9ries : on les lave vite.",
        L"Un bureau propre et rang\u00E9 aide \u00E0 se concentrer, et limite la poussi\u00E8re.",
        L"Linge sale au panier, linge propre \u00E0 l'armoire : fini les mauvaises odeurs !",
        L"A\u00E9rer dix minutes par jour renouvelle l'air et chasse l'humidit\u00E9.",
        L"Un lit fait, c'est une chambre plus saine et plus agr\u00E9able." };
    const wchar_t* NQ_RESULTAT[NQ_NB_MISSIONS] = {
        L"D\u00E9chets jet\u00E9s \u00E0 la poubelle", L"Verres pos\u00E9s sur le plateau", L"Bureau rang\u00E9",
        L"V\u00EAtements tri\u00E9s : armoire et panier", L"Chambre a\u00E9r\u00E9e", L"Lit fait" };
    // ---------------- Couleurs et projection ----------------
    auto nqC = [](int r, int g, int b, int a = 255)
        {
            return sf::Color(static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g),
                static_cast<std::uint8_t>(b), static_cast<std::uint8_t>(a));
        };
    auto nqMul = [](sf::Color c, float k)
        {
            auto f = [&](int v) { return static_cast<std::uint8_t>(std::clamp(static_cast<int>(v * k), 0, 255)); };
            return sf::Color(f(c.r), f(c.g), f(c.b), c.a);
        };
    auto nqMel = [](sf::Color a, sf::Color b, float k)
        {
            auto f = [&](int u, int v) { return static_cast<std::uint8_t>(u + (v - u) * k); };
            return sf::Color(f(a.r, b.r), f(a.g, b.g), f(a.b, b.b), f(a.a, b.a));
        };
    auto nqAlpha = [](sf::Color c, float a)
        {
            c.a = static_cast<std::uint8_t>(std::clamp(a, 0.f, 255.f));
            return c;
        };
    auto nqIso = [&](float x, float y, float z) -> sf::Vector2f
        {
            return sf::Vector2f(NQ_OX + (x - y) * NQ_TW, NQ_OY + (x + y) * NQ_TH - z);
        };
    // Conversions ecran <-> scene (le zoom ne change pas les hitbox : on convertit le pointeur)
    auto nqVersMonde = [&](sf::Vector2f e) -> sf::Vector2f
        {
            return sf::Vector2f(NQ_PX + (e.x - NQ_PX - NQ_DX) / NQ_ZOOM, NQ_PY + (e.y - NQ_PY - NQ_DY) / NQ_ZOOM);
        };
    auto nqVersEcran = [&](sf::Vector2f w) -> sf::Vector2f
        {
            return sf::Vector2f(NQ_PX + NQ_DX + (w.x - NQ_PX) * NQ_ZOOM, NQ_PY + NQ_DY + (w.y - NQ_PY) * NQ_ZOOM);
        };
    auto nqAlea = [&]() -> float
        {
            nqGraine = nqGraine * 1664525u + 1013904223u;
            return static_cast<float>((nqGraine >> 8) & 0xFFFFu) / 65535.f;
        };

    // ---------------- Primitives de dessin (maillage de triangles) ----------------
    auto nqV = [&](sf::Vector2f p, sf::Color c)
        {
            sf::Vertex v;
            v.position = p;
            v.color = c;
            nqCible->append(v);
        };
    auto nqTri = [&](sf::Vector2f a, sf::Vector2f b, sf::Vector2f c, sf::Color col)
        {
            nqV(a, col); nqV(b, col); nqV(c, col);
        };
    auto nqQuad4 = [&](sf::Vector2f a, sf::Vector2f b, sf::Vector2f c, sf::Vector2f d,
        sf::Color ca, sf::Color cb, sf::Color cc, sf::Color cd)
        {
            nqV(a, ca); nqV(b, cb); nqV(c, cc);
            nqV(a, ca); nqV(c, cc); nqV(d, cd);
        };
    auto nqQuad = [&](sf::Vector2f a, sf::Vector2f b, sf::Vector2f c, sf::Vector2f d, sf::Color col)
        {
            nqQuad4(a, b, c, d, col, col, col, col);
        };
    // degrade : a et b ont la couleur c1, c et d la couleur c2
    auto nqQuadG = [&](sf::Vector2f a, sf::Vector2f b, sf::Vector2f c, sf::Vector2f d,
        sf::Color c1, sf::Color c2)
        {
            nqQuad4(a, b, c, d, c1, c1, c2, c2);
        };
    auto nqPoly = [&](const std::vector<sf::Vector2f>& pts, sf::Color col)
        {
            for (std::size_t i = 1; i + 1 < pts.size(); i++)
                nqTri(pts[0], pts[i], pts[i + 1], col);
        };
    auto nqEll = [&](float cx, float cy, float rx, float ry, sf::Color col, int n = 18)
        {
            for (int i = 0; i < n; i++)
            {
                const float a0 = 6.2831853f * i / n, a1 = 6.2831853f * (i + 1) / n;
                nqTri({ cx, cy }, { cx + rx * std::cos(a0), cy + ry * std::sin(a0) },
                    { cx + rx * std::cos(a1), cy + ry * std::sin(a1) }, col);
            }
        };
    auto nqLigne = [&](sf::Vector2f a, sf::Vector2f b, float ep, sf::Color col)
        {
            const float dx = b.x - a.x, dy = b.y - a.y;
            const float l = std::max(0.001f, std::sqrt(dx * dx + dy * dy));
            const float nx2 = -dy / l * ep * 0.5f, ny2 = dx / l * ep * 0.5f;
            nqQuad({ a.x + nx2, a.y + ny2 }, { b.x + nx2, b.y + ny2 },
                { b.x - nx2, b.y - ny2 }, { a.x - nx2, a.y - ny2 }, col);
        };
    auto nqAnneau = [&](float cx, float cy, float rx, float ry, float ep, sf::Color col, int n = 28)
        {
            for (int i = 0; i < n; i++)
            {
                const float a0 = 6.2831853f * i / n, a1 = 6.2831853f * (i + 1) / n;
                const float c0 = std::cos(a0), s0 = std::sin(a0), c1 = std::cos(a1), s1 = std::sin(a1);
                nqQuad({ cx + (rx + ep) * c0, cy + (ry + ep) * s0 }, { cx + (rx + ep) * c1, cy + (ry + ep) * s1 },
                    { cx + rx * c1, cy + ry * s1 }, { cx + rx * c0, cy + ry * s0 }, col);
            }
        };
    auto nqContour = [&](const std::vector<sf::Vector2f>& pts, float ep, sf::Color col)
        {
            for (std::size_t i = 0; i < pts.size(); i++)
                nqLigne(pts[i], pts[(i + 1) % pts.size()], ep, col);
        };
    auto nqRect = [&](float x, float y, float w, float h, sf::Color col)
        {
            nqQuad({ x, y }, { x + w, y }, { x + w, y + h }, { x, y + h }, col);
        };

    // Enveloppe convexe (pour les hitbox et les ombres)
    auto nqHull = [](std::vector<sf::Vector2f> p) -> std::vector<sf::Vector2f>
        {
            std::sort(p.begin(), p.end(), [](const sf::Vector2f& a, const sf::Vector2f& b)
                { return a.x < b.x || (a.x == b.x && a.y < b.y); });
            if (p.size() < 3) return p;
            auto cross = [](sf::Vector2f o, sf::Vector2f a, sf::Vector2f b)
                { return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x); };
            std::vector<sf::Vector2f> h(2 * p.size());
            std::size_t k = 0;
            for (std::size_t i = 0; i < p.size(); i++)
            {
                while (k >= 2 && cross(h[k - 2], h[k - 1], p[i]) <= 0.f) k--;
                h[k++] = p[i];
            }
            for (std::size_t i = p.size() - 1, t = k + 1; i > 0; i--)
            {
                while (k >= t && cross(h[k - 2], h[k - 1], p[i - 1]) <= 0.f) k--;
                h[k++] = p[i - 1];
            }
            h.resize(k - 1);
            return h;
        };
    // Point dans un polygone convexe (quel que soit le sens des sommets)
    auto nqDansPoly = [](sf::Vector2f p, const std::vector<sf::Vector2f>& poly) -> bool
        {
            if (poly.size() < 3) return false;
            bool pos = false, neg = false;
            for (std::size_t i = 0; i < poly.size(); i++)
            {
                const sf::Vector2f a = poly[i], b = poly[(i + 1) % poly.size()];
                const float cr = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
                if (cr > 0.f) pos = true;
                if (cr < 0.f) neg = true;
                if (pos && neg) return false;
            }
            return true;
        };

    // Plans et volumes isometriques
    auto nqPlanSol = [&](float x0, float x1, float y0, float y1, float z, sf::Color col)
        {
            nqQuad(nqIso(x0, y0, z), nqIso(x1, y0, z), nqIso(x1, y1, z), nqIso(x0, y1, z), col);
        };
    auto nqPlanX = [&](float x, float y0, float y1, float z0, float z1, sf::Color col)
        {
            nqQuad(nqIso(x, y0, z0), nqIso(x, y1, z0), nqIso(x, y1, z1), nqIso(x, y0, z1), col);
        };
    auto nqPlanY = [&](float y, float x0, float x1, float z0, float z1, sf::Color col)
        {
            nqQuad(nqIso(x0, y, z0), nqIso(x1, y, z0), nqIso(x1, y, z1), nqIso(x0, y, z1), col);
        };
    // Boite : 3 faces visibles (haut, face x = x1, face y = y1). pr = projection (monde ou locale)
    auto nqBoite = [&](auto&& pr, float x0, float x1, float y0, float y1, float z0, float z1,
        sf::Color cH, sf::Color cD, sf::Color cG)
        {
            nqQuad(pr(x0, y1, z0), pr(x1, y1, z0), pr(x1, y1, z1), pr(x0, y1, z1), cG);
            nqQuad(pr(x1, y0, z0), pr(x1, y1, z0), pr(x1, y1, z1), pr(x1, y0, z1), cD);
            nqQuad(pr(x0, y0, z1), pr(x1, y0, z1), pr(x1, y1, z1), pr(x0, y1, z1), cH);
        };
    auto nqBois = [&](float x0, float x1, float y0, float y1, float z0, float z1, sf::Color c)
        {
            nqBoite(nqIso, x0, x1, y0, y1, z0, z1, c, nqMul(c, 0.86f), nqMul(c, 0.72f));
        };
    // Cylindre vertical (poubelle, panier, pot...)
    auto nqCyl = [&](float cx, float cy, float r, float z0, float z1, sf::Color cHaut,
        sf::Color cCote, sf::Color cInt)
        {
            const sf::Vector2f b = nqIso(cx, cy, z0), t = nqIso(cx, cy, z1);
            const float rx = r * 1.4142f * NQ_TW, ry = r * 1.4142f * NQ_TH;
            nqEll(b.x, b.y, rx, ry, nqMul(cCote, 0.7f));
            nqQuad4({ b.x - rx, b.y }, { b.x, b.y }, { t.x, t.y }, { t.x - rx, t.y },
                nqMul(cCote, 0.78f), nqMul(cCote, 0.95f), nqMul(cCote, 0.95f), nqMul(cCote, 0.78f));
            nqQuad4({ b.x, b.y }, { b.x + rx, b.y }, { t.x + rx, t.y }, { t.x, t.y },
                nqMul(cCote, 0.95f), nqMul(cCote, 1.08f), nqMul(cCote, 1.08f), nqMul(cCote, 0.95f));
            nqEll(t.x, t.y, rx, ry, cHaut);
            nqEll(t.x, t.y + 0.5f, rx * 0.84f, ry * 0.84f, cInt);
        };
    // Ombre douce au sol d'un volume (deux couches : bord flou, coeur plus fonce)
    auto nqOmbre = [&](float x0, float x1, float y0, float y1, float h)
        {
            const float sx = 0.18f * h / 100.f, sy = 0.34f * h / 100.f;
            std::vector<sf::Vector2f> pts;
            for (int i = 0; i < 4; i++)
            {
                const float px = (i == 0 || i == 3) ? x0 : x1, py = (i < 2) ? y0 : y1;
                pts.push_back(nqIso(px, py, 0.3f));
                pts.push_back(nqIso(px + sx, py + sy, 0.3f));
            }
            std::vector<sf::Vector2f> grand;
            for (int i = 0; i < 4; i++)
            {
                const float px = (i == 0 || i == 3) ? x0 - 0.1f : x1 + 0.1f, py = (i < 2) ? y0 - 0.1f : y1 + 0.1f;
                grand.push_back(nqIso(px, py, 0.3f));
                grand.push_back(nqIso(px + sx * 1.2f, py + sy * 1.2f, 0.3f));
            }
            nqPoly(nqHull(grand), nqC(60, 36, 20, 20));
            nqPoly(nqHull(pts), nqC(60, 36, 20, 34));
        };

    // ========================================================================
    // NQIYA : DESSIN DES OBJETS (petites icones isometriques)
    //   a = point de contact avec le support, s = echelle, ang = rotation au sol,
    //   al = opacite (0..1). Les coordonnees (u, v, h) sont locales au sol.
    // ========================================================================
    auto nqDessinerObjet = [&](int kind, int variante, bool sale, sf::Vector2f a, float s, float ang, float al)
        {
            (void)sale;
            const float ca = std::cos(ang), sa = std::sin(ang);
            auto pr = [&](float u, float v, float h) -> sf::Vector2f
                {
                    const float gx = u * ca - v * sa;
                    const float gy = u * sa + v * ca;
                    return sf::Vector2f(a.x + (gx - gy) * s, a.y + (gx + gy) * 0.5f * s - h * s);
                };
            auto Cc = [&](sf::Color c) { c.a = static_cast<std::uint8_t>(c.a * al); return c; };
            auto plat = [&](float u0, float u1, float v0, float v1, float h, sf::Color c)
                {
                    nqQuad(pr(u0, v0, h), pr(u1, v0, h), pr(u1, v1, h), pr(u0, v1, h), Cc(c));
                };
            auto boite = [&](float u0, float u1, float v0, float v1, float h0, float h1,
                sf::Color cH, float kD = 0.84f, float kG = 0.7f)
                {
                    nqBoite(pr, u0, u1, v0, v1, h0, h1, Cc(cH), Cc(nqMul(cH, kD)), Cc(nqMul(cH, kG)));
                };

            // ombre portee
            nqEll(a.x + 3.f * s, a.y + 1.5f * s, 15.f * s, 6.5f * s, Cc(nqC(0, 0, 0, 36)));

            // taches et odeur des vetements sales
            auto taches = [&]()
                {
                    nqEll(pr(-4, -2, 2).x, pr(-4, -2, 2).y, 3.2f * s, 2.2f * s, Cc(nqC(122, 88, 50, 200)), 10);
                    nqEll(pr(5, 4, 2).x, pr(5, 4, 2).y, 2.6f * s, 1.8f * s, Cc(nqC(110, 78, 44, 190)), 10);
                    nqEll(pr(0, 8, 2).x, pr(0, 8, 2).y, 2.2f * s, 1.6f * s, Cc(nqC(128, 96, 56, 180)), 10);
                    const sf::Vector2f b = pr(0, 0, 8);
                    for (int i = 0; i < 2; i++)
                    {
                        float px = b.x + (i ? 8.f : -8.f) * s, py = b.y;
                        for (int j = 1; j <= 3; j++)
                        {
                            const float qx = b.x + (i ? 8.f : -8.f) * s + std::sin(nqTemps * 3.f + i * 2.f + j * 1.3f) * 2.4f * s;
                            const float qy = b.y - j * 6.f * s;
                            nqLigne({ px, py }, { qx, qy }, 1.5f * s, Cc(nqC(120, 170, 60, 170)));
                            px = qx; py = qy;
                        }
                    }
                };

            switch (kind)
            {
            case NQ_K_PAPIER:
            {
                const sf::Color b = variante ? nqC(246, 240, 214) : nqC(250, 250, 246);
                boite(-6, 6, -6, 6, 0, 8, b);
                nqTri(pr(-6, -6, 8), pr(6, -6, 8), pr(0, 0, 13), Cc(nqMul(b, 1.0f)));
                nqTri(pr(6, -6, 8), pr(6, 6, 8), pr(0, 0, 13), Cc(nqMul(b, 0.9f)));
                nqTri(pr(6, 6, 8), pr(-6, 6, 8), pr(0, 0, 13), Cc(nqMul(b, 0.8f)));
                nqTri(pr(-6, 6, 8), pr(-6, -6, 8), pr(0, 0, 13), Cc(nqMul(b, 0.95f)));
                nqLigne(pr(-6, -6, 8), pr(0, 0, 13), 1.f, Cc(nqC(170, 170, 165, 160)));
                break;
            }
            case NQ_K_EMBALLAGE:
            {
                const sf::Color b = variante ? nqC(70, 130, 200) : nqC(214, 70, 60);
                boite(-11, -9, -5, 5, 0, 3, nqC(205, 208, 214));
                boite(9, 11, -5, 5, 0, 3, nqC(205, 208, 214));
                boite(-9, 9, -6, 6, 0, 4.5f, b);
                plat(-9, 9, -2, 2, 4.6f, variante ? nqC(240, 240, 235) : nqC(245, 205, 70));
                break;
            }
            case NQ_K_BOUTEILLE:
            {
                const sf::Color v = nqC(176, 222, 240, 235);
                boite(-12, 8, -4, 4, 0, 8, v);
                boite(8, 12, -2, 2, 2, 6, v);
                boite(12, 14.5f, -2.6f, 2.6f, 2, 6.2f, nqC(40, 120, 200));
                plat(-6, 2, -4, 4, 8.1f, nqC(240, 248, 250));
                plat(-6, 2, -1.2f, 1.2f, 8.2f, nqC(60, 150, 210));
                break;
            }
            case NQ_K_VERRE:
            {
                const sf::Vector2f b = pr(0, 0, 0), t = pr(0, 0, 24);
                const float rb = 7.f * s, rt = 9.f * s;
                nqEll(b.x, b.y, rb, rb * 0.5f, Cc(nqC(150, 205, 225, 170)));
                nqQuad({ b.x - rb, b.y }, { b.x + rb, b.y }, { t.x + rt, t.y }, { t.x - rt, t.y }, Cc(nqC(200, 236, 246, 165)));
                nqQuad({ b.x - rb, b.y }, { b.x + rb, b.y }, { b.x + rb * 1.05f, b.y - 7.f * s }, { b.x - rb * 1.05f, b.y - 7.f * s }, Cc(nqC(120, 190, 230, 170)));
                nqQuad({ b.x - rb * 0.6f, b.y - 2.f * s }, { b.x - rb * 0.25f, b.y - 2.f * s },
                    { t.x - rt * 0.25f, t.y + 2.f * s }, { t.x - rt * 0.6f, t.y + 2.f * s }, Cc(nqC(255, 255, 255, 120)));
                nqEll(t.x, t.y, rt, rt * 0.5f, Cc(nqC(228, 246, 252, 190)));
                nqEll(t.x, t.y + 1.f, rt * 0.8f, rt * 0.38f, Cc(nqC(150, 205, 228, 150)));
                break;
            }
            case NQ_K_TASSE:
            {
                const sf::Vector2f b = pr(0, 0, 0), t = pr(0, 0, 18);
                const float rb = 7.f * s, rt = 8.f * s;
                const sf::Color c = variante ? nqC(70, 140, 150) : nqC(204, 112, 72);
                nqEll(b.x, b.y, rb, rb * 0.5f, Cc(nqMul(c, 0.7f)));
                nqQuad4({ b.x - rb, b.y }, { b.x, b.y }, { t.x, t.y }, { t.x - rt, t.y }, Cc(nqMul(c, 0.8f)), Cc(c), Cc(c), Cc(nqMul(c, 0.8f)));
                nqQuad4({ b.x, b.y }, { b.x + rb, b.y }, { t.x + rt, t.y }, { t.x, t.y }, Cc(c), Cc(nqMul(c, 1.1f)), Cc(nqMul(c, 1.1f)), Cc(c));
                nqAnneau(t.x + rt + 2.5f * s, (t.y + b.y) / 2.f, 3.2f * s, 4.f * s, 2.2f * s, Cc(nqMul(c, 0.85f)), 14);
                nqEll(t.x, t.y, rt, rt * 0.5f, Cc(nqMul(c, 1.15f)));
                nqEll(t.x, t.y + 0.8f, rt * 0.78f, rt * 0.37f, Cc(nqC(92, 56, 40)));
                break;
            }
            case NQ_K_LIVRE:
            {
                const sf::Color c = variante == 0 ? nqC(178, 56, 56) : (variante == 1 ? nqC(50, 130, 140) : nqC(60, 80, 150));
                nqBoite(pr, -11, 11, -8, 8, 0, 5, Cc(c), Cc(nqC(240, 234, 214)), Cc(nqMul(c, 0.7f)));
                plat(-8, 8, -2.5f, 2.5f, 5.1f, nqC(230, 190, 90));
                plat(-9, 9, 5.5f, 7, 5.1f, nqMul(c, 1.15f));
                break;
            }
            case NQ_K_CAHIER:
            {
                const sf::Color c = variante ? nqC(84, 160, 110) : nqC(70, 120, 190);
                boite(-9, 9, -12, 12, 0, 2.6f, c);
                plat(-4, 5, -7, 2, 2.7f, nqC(245, 245, 240));
                for (int i = -2; i <= 2; i++)
                {
                    const sf::Vector2f q = pr(-9, i * 4.5f, 2.8f);
                    nqEll(q.x, q.y, 1.8f * s, 1.2f * s, Cc(nqC(70, 70, 80)), 8);
                }
                break;
            }
            case NQ_K_STYLO:
            {
                boite(-13, 11, -1.6f, 1.6f, 0, 3.2f, nqC(50, 90, 200));
                boite(11, 14, -1.1f, 1.1f, 0.6f, 2.6f, nqC(236, 206, 164));
                plat(-10, -4, -0.4f, 0.4f, 3.3f, nqC(215, 220, 228));
                break;
            }
            case NQ_K_REGLE:
            {
                boite(-15, 15, -3, 3, 0, 1.4f, nqC(240, 205, 90));
                for (int i = -12; i <= 12; i += 3)
                    plat(i - 0.2f, i + 0.2f, -3, -0.6f, 1.5f, nqC(110, 80, 20));
                break;
            }
            case NQ_K_SURLIGNEUR:
            {
                boite(-10, 8, -2.4f, 2.4f, 0, 4.8f, nqC(200, 232, 60));
                boite(8, 11.5f, -2.7f, 2.7f, 0, 5.2f, nqC(60, 64, 74));
                break;
            }
            case NQ_K_TSHIRT:
            {
                const sf::Color c = nqC(70, 130, 205);
                plat(-9, 9, -11, 11, 1.5f, c);
                nqQuad(pr(-9, -11, 1.5f), pr(-9, -4, 1.5f), pr(-17, -2, 1.5f), pr(-17, -9, 1.5f), Cc(nqMul(c, 0.92f)));
                nqQuad(pr(9, -11, 1.5f), pr(17, -9, 1.5f), pr(17, -2, 1.5f), pr(9, -4, 1.5f), Cc(nqMul(c, 0.92f)));
                plat(-3, 3, -11, -8, 1.6f, nqMul(c, 0.6f));
                plat(-9, 9, 8, 11, 1.6f, nqMul(c, 0.85f));
                break;
            }
            case NQ_K_JEAN:
            {
                const sf::Color c = nqC(58, 92, 152);
                plat(-8, 8, -12, -5, 1.5f, nqMul(c, 1.1f));
                plat(-8, -1, -5, 14, 1.5f, c);
                plat(1, 8, -5, 14, 1.5f, c);
                plat(-0.4f, 0.4f, -5, 14, 1.6f, nqMul(c, 0.7f));
                plat(-8, 8, -12, -10, 1.6f, nqC(150, 105, 60));
                plat(-1.2f, 1.2f, -12, -10, 1.7f, nqC(230, 200, 90));
                break;
            }
            case NQ_K_PULL:
            {
                const sf::Color c = nqC(92, 164, 112);
                plat(-9, 9, -11, 11, 1.5f, c);
                nqQuad(pr(-9, -11, 1.5f), pr(-9, -3, 1.5f), pr(-21, 6, 1.5f), pr(-21, -2, 1.5f), Cc(nqMul(c, 0.9f)));
                nqQuad(pr(9, -11, 1.5f), pr(21, -2, 1.5f), pr(21, 6, 1.5f), pr(9, -3, 1.5f), Cc(nqMul(c, 0.9f)));
                plat(-9, 9, 7, 11, 1.6f, nqMul(c, 0.78f));
                plat(-9, 9, -1.5f, 1.5f, 1.6f, nqC(236, 230, 200));
                break;
            }
            case NQ_K_CHAUSSETTE:
            {
                plat(-4, 4, -12, 4, 1.5f, nqC(238, 236, 226));
                plat(-4, 10, 4, 11, 1.5f, nqC(238, 236, 226));
                plat(-4, 4, -12, -9, 1.6f, nqC(210, 70, 70));
                taches();
                break;
            }
            case NQ_K_CHEMISE:
            {
                const sf::Color c = nqC(226, 214, 176);
                plat(-9, 9, -11, 11, 1.5f, c);
                nqQuad(pr(-9, -11, 1.5f), pr(-9, -4, 1.5f), pr(-18, 0, 1.5f), pr(-18, -7, 1.5f), Cc(nqMul(c, 0.92f)));
                nqQuad(pr(9, -11, 1.5f), pr(18, -7, 1.5f), pr(18, 0, 1.5f), pr(9, -4, 1.5f), Cc(nqMul(c, 0.92f)));
                nqTri(pr(-5, -11, 1.7f), pr(0, -6, 1.7f), pr(5, -11, 1.7f), Cc(nqC(250, 248, 240)));
                plat(-0.4f, 0.4f, -6, 11, 1.7f, nqMul(c, 0.7f));
                taches();
                break;
            }
            case NQ_K_SHORT:
            {
                const sf::Color c = nqC(170, 150, 96);
                plat(-9, 9, -10, -3, 1.5f, nqMul(c, 1.1f));
                plat(-9, -1, -3, 6, 1.5f, c);
                plat(1, 9, -3, 6, 1.5f, c);
                taches();
                break;
            }
            case NQ_K_OREILLER:
            {
                const sf::Color c = nqC(246, 246, 250);
                boite(-17, 17, -11, 11, 0, 9, c, 0.92f, 0.82f);
                plat(-12, 12, -7, 7, 9.1f, nqC(253, 253, 255));
                plat(-17, 17, -0.5f, 0.5f, 9.2f, nqC(214, 220, 232));
                plat(-17, 17, 9, 11, 9.2f, variante ? nqC(120, 190, 200) : nqC(230, 170, 120));
                break;
            }
            case NQ_K_COUVERTURE:
            {
                const sf::Color c = nqC(206, 108, 74);
                boite(-17, 17, -13, 13, 0, 7, c);
                plat(-17, 17, -8, -5, 7.1f, nqC(240, 224, 190));
                plat(-17, 17, 4, 7, 7.1f, nqC(240, 224, 190));
                for (int i = -6; i <= 6; i += 3)
                    nqLigne(pr(17.5f, i * 2.f, 2), pr(21, i * 2.f, 0), 1.2f, Cc(nqC(240, 224, 190)));
                break;
            }
            default: break;
            }
        };

    // Zone cliquable (ellipse) d'un objet, centre et rayons a l'ecran
    // MODIF : l'objet calcule sa position et teste le clic
    auto nqPosObjet = [&](const NqObj& o) -> sf::Vector2f { return o.positionEcran(nqIso); };
    auto nqSurObjet = [&](const NqObj& o, sf::Vector2f p) -> bool { return o.estSous(p, nqPosObjet(o)); };
    // Objet pose sous la main (le plus proche de la camera si plusieurs se chevauchent)
    auto nqTrouver = [&](sf::Vector2f p) -> int
        {
            int meilleur = -1;
            float prof = -1000.f;
            for (int i = 0; i < static_cast<int>(nqObjs.size()); i++)
            {
                const NqObj& o = nqObjs[static_cast<std::size_t>(i)];
                if (!o.estEnPlace() || !nqSurObjet(o, p)) continue;
                const float k = o.profondeur();
                if (k > prof) { prof = k; meilleur = i; }
            }
            return meilleur;
        };

    // ========================================================================
    // NQIYA : CREATION DE LA CHAMBRE (objets, zones a nettoyer, destinations)
    // ========================================================================
    auto nqCreer = [&]()
        {
            nqObjs.clear(); nqZones.clear(); nqDests.clear(); nqParts.clear(); nqFlots.clear();

            auto obj = [&](int kind, int mission, int groupe, float x, float y, float z,
                float ang, bool sale = false, int variante = 0)
                {
                    // MODIF : construction par le constructeur de NqObj
                    nqObjs.push_back(NqObj(kind, mission, groupe, x, y, z, ang, sale, variante));
                };
            // Mission 1 : dechets au sol
            obj(NQ_K_PAPIER, 0, 0, 3.9f, 3.6f, 0.f, 0.4f, false, 0);
            obj(NQ_K_PAPIER, 0, 0, 6.4f, 4.1f, 0.f, -0.5f, false, 1);
            obj(NQ_K_EMBALLAGE, 0, 0, 5.3f, 2.9f, 0.f, 0.3f, false, 0);
            obj(NQ_K_EMBALLAGE, 0, 0, 2.8f, 5.0f, 0.f, -0.6f, false, 1);
            obj(NQ_K_BOUTEILLE, 0, 0, 6.9f, 5.5f, 0.f, 0.5f);
            obj(NQ_K_BOUTEILLE, 0, 0, 4.1f, 6.2f, 0.f, -0.3f);
            // Mission 2 : verres et tasses
            obj(NQ_K_VERRE, 1, 0, 1.2f, 6.5f, 0.f, 0.f);
            obj(NQ_K_TASSE, 1, 0, 6.3f, 2.2f, 37.f, 0.f, false, 1);
            obj(NQ_K_VERRE, 1, 0, 5.0f, 4.6f, 0.f, 0.f);
            obj(NQ_K_TASSE, 1, 0, 2.6f, 3.9f, 0.f, 0.f, false, 0);
            // Mission 3 : bureau (groupe 0 livre, 1 cahier, 2 fourniture)
            obj(NQ_K_LIVRE, 2, 0, 5.5f, 0.7f, 63.f, -0.3f, false, 0);
            obj(NQ_K_CAHIER, 2, 1, 6.2f, 0.7f, 63.f, 0.35f, false, 1);
            obj(NQ_K_REGLE, 2, 2, 6.9f, 0.7f, 63.f, -0.2f);
            obj(NQ_K_SURLIGNEUR, 2, 2, 7.45f, 0.85f, 63.f, 0.3f);
            obj(NQ_K_STYLO, 2, 2, 5.3f, 1.3f, 63.f, 0.4f);
            obj(NQ_K_CAHIER, 2, 1, 6.0f, 1.3f, 63.f, -0.3f, false, 0);
            obj(NQ_K_LIVRE, 2, 0, 6.7f, 1.3f, 63.f, 0.25f, false, 1);
            // Mission 4 : vetements (groupe 0 propre, 1 sale)
            obj(NQ_K_TSHIRT, 3, 0, 4.7f, 5.5f, 0.f, -0.2f);
            obj(NQ_K_JEAN, 3, 0, 5.8f, 6.3f, 0.f, 0.3f);
            obj(NQ_K_PULL, 3, 0, 1.3f, 3.3f, 28.f, 0.2f);
            obj(NQ_K_CHAUSSETTE, 3, 1, 3.3f, 4.4f, 0.f, 0.5f, true);
            obj(NQ_K_CHEMISE, 3, 1, 0.9f, 2.5f, 28.f, -0.3f, true);
            obj(NQ_K_SHORT, 3, 1, 6.0f, 3.4f, 0.f, 0.2f, true);
            // Mission 6 : lit (groupe 0 oreiller, 1 couverture)
            obj(NQ_K_OREILLER, 5, 0, 1.35f, 1.55f, 28.f, 0.5f, false, 0);
            obj(NQ_K_OREILLER, 5, 0, 2.9f, 3.0f, 0.f, -0.4f, false, 1);
            obj(NQ_K_COUVERTURE, 5, 1, 1.3f, 4.9f, 0.f, 0.3f);


            // Destinations (hitbox ecran convexe calculee depuis la perspective)
            nqDests.assign(NQ_D_NB, NqDest{});
            auto dest = [&](int id, int mission, int groupe, int cap, std::vector<sf::Vector2f> pts,
                std::vector<sf::Vector3f> slots)
                {
                    // MODIF : construction par le constructeur de NqDest
                    nqDests[static_cast<std::size_t>(id)] = NqDest(mission, groupe, cap, nqHull(pts), slots);
                };
            auto pied = [&](float x0, float x1, float y0, float y1, float z0, float z1)
                {
                    std::vector<sf::Vector2f> v;
                    for (float x : { x0, x1 }) for (float y : { y0, y1 }) for (float z : { z0, z1 })
                        v.push_back(nqIso(x, y, z));
                    return v;
                };
            auto rectCyl = [&](float cx, float cy, float r, float h)
                {
                    const sf::Vector2f b = nqIso(cx, cy, 0.f);
                    const float rx = r * 1.4142f * NQ_TW + 4.f, ry = r * 1.4142f * NQ_TH + 4.f;
                    return std::vector<sf::Vector2f>{ { b.x - rx, b.y - h - ry }, { b.x + rx, b.y - h - ry },
                        { b.x + rx, b.y + ry }, { b.x - rx, b.y + ry } };
                };
            dest(NQ_D_OREILLER_A, 5, 0, 1, pied(0.15f, 1.15f, 0.65f, 1.45f, 28.f, 40.f), { {0.65f, 1.05f, 28.f} });
            dest(NQ_D_OREILLER_B, 5, 0, 1, pied(1.15f, 2.1f, 0.65f, 1.45f, 28.f, 40.f), { {1.62f, 1.05f, 28.f} });
            dest(NQ_D_LIT, 5, 1, 1, pied(0.05f, 2.15f, 0.6f, 4.0f, 28.f, 30.f), {});
            dest(NQ_D_POUBELLE, 0, -1, 99, rectCyl(7.2f, 2.5f, 0.33f, 34.f), {});
            dest(NQ_D_PLATEAU, 1, -1, 4, pied(2.7f, 3.5f, 5.8f, 6.5f, 41.f, 60.f),
                { {2.95f, 6.0f, 44.f}, {3.3f, 6.0f, 44.f}, {2.95f, 6.32f, 44.f}, {3.3f, 6.32f, 44.f} });
            dest(NQ_D_ETAGERE, 2, 0, 2, pied(0.f, 0.65f, 0.8f, 3.7f, 98.f, 124.f),
                { {0.32f, 2.3f, 101.5f}, {0.32f, 3.0f, 101.5f} });
            dest(NQ_D_BAC, 2, 1, 2, pied(5.85f, 6.75f, 0.02f, 0.45f, 63.f, 76.f),
                { {6.3f, 0.24f, 65.5f}, {6.3f, 0.24f, 68.8f} });
            dest(NQ_D_POT, 2, 2, 3, pied(5.0f, 5.45f, 0.05f, 0.5f, 63.f, 96.f), {});
            dest(NQ_D_ARMOIRE, 3, 0, 99, pied(2.8f, 4.6f, 0.f, 0.95f, 0.f, 135.f), {});
            dest(NQ_D_PANIER, 3, 1, 99, rectCyl(3.5f, 1.9f, 0.34f, 38.f), {});

            nqPolyFenetre = nqHull(pied(5.1f, 7.3f, 0.f, 0.f, 56.f, 138.f));
        };

    // Etat d'une mission : (actions faites, actions totales)
    auto nqCompte = [&](int m) -> std::pair<int, int>
        {
            int d = 0, t = 0;
            for (const NqObj& o : nqObjs) if (o.appartientA(m)) { t++; if (o.estRange()) d++; }
            for (const NqZone& z : nqZones) if (z.appartientA(m)) { t++; if (z.estNettoyee()) d++; }
            if (m == 4) { t++; if (nqFenetreOuverte) d++; }
            return { d, t };
        };
    // 0 non commencee, 1 en cours, 2 terminee
    auto nqEtatMission = [&](int m) -> int
        {
            const std::pair<int, int> c = nqCompte(m);
            if (c.second > 0 && c.first >= c.second) return 2;
            return c.first > 0 ? 1 : 0;
        };
    auto nqMissionAffichee = [&]() -> int
        {
            if (nqEtatMission(nqMissionCourante) != 2) return nqMissionCourante;
            for (int m = 0; m < NQ_NB_MISSIONS; m++)
                if (nqEtatMission(m) != 2) return m;
            return NQ_NB_MISSIONS - 1;
        };
    auto nqActionsTotal = [&]() -> std::pair<int, int>
        {
            int d = 0, t = 0;
            for (int m = 0; m < NQ_NB_MISSIONS; m++) { const auto c = nqCompte(m); d += c.first; t += c.second; }
            return { d, t };
        };
    auto nqOuverture = [&](float now) -> float
        {
            if (!nqFenetreOuverte) return 0.f;
            const float u = std::clamp((now - nqFenetreT0) / 1.4f, 0.f, 1.f);
            return u * u * (3.f - 2.f * u);
        };

    // ========================================================================
    // NQIYA : DESSIN DE LA CHAMBRE (sol, murs, meubles)
    // ========================================================================
    // Sol en parquet, avec bord d'epaisseur
    auto nqDessinerSol = [&]()
        {
            nqBoite(nqIso, 0.f, 8.f, 0.f, 8.f, -14.f, 0.f, nqC(0, 0, 0), nqC(132, 92, 58), nqC(108, 74, 46));
            for (int ix = 0; ix < 8; ix++)
                for (int iy = 0; iy < 8; iy++)
                {
                    const float k = 0.93f + 0.07f * static_cast<float>((ix * 5 + iy * 3) % 4) / 3.f;
                    nqPlanSol(static_cast<float>(ix), ix + 1.f, static_cast<float>(iy), iy + 1.f, 0.f,
                        nqMul(nqC(216, 168, 114), k));
                    for (int p = 1; p <= 3; p++)
                    {
                        const float f = 0.25f * p;
                        if ((ix + iy) % 2 == 0)
                            nqLigne(nqIso(static_cast<float>(ix), iy + f, 0.f), nqIso(ix + 1.f, iy + f, 0.f), 1.f, nqC(150, 104, 62, 100));
                        else
                            nqLigne(nqIso(ix + f, static_cast<float>(iy), 0.f), nqIso(ix + f, iy + 1.f, 0.f), 1.f, nqC(150, 104, 62, 100));
                    }
                }
            for (int i = 0; i <= 8; i++)
            {
                nqLigne(nqIso(static_cast<float>(i), 0.f, 0.f), nqIso(static_cast<float>(i), 8.f, 0.f), 1.2f, nqC(128, 86, 50, 120));
                nqLigne(nqIso(0.f, static_cast<float>(i), 0.f), nqIso(8.f, static_cast<float>(i), 0.f), 1.2f, nqC(128, 86, 50, 120));
            }
            // ombre portee des murs sur le sol
            nqQuad4(nqIso(0.f, 0.f, 0.f), nqIso(8.f, 0.f, 0.f), nqIso(8.f, 0.6f, 0.f), nqIso(0.f, 0.6f, 0.f),
                nqC(70, 40, 20, 50), nqC(70, 40, 20, 50), nqC(70, 40, 20, 0), nqC(70, 40, 20, 0));
            nqQuad4(nqIso(0.f, 0.f, 0.f), nqIso(0.f, 8.f, 0.f), nqIso(0.6f, 8.f, 0.f), nqIso(0.6f, 0.f, 0.f),
                nqC(70, 40, 20, 50), nqC(70, 40, 20, 50), nqC(70, 40, 20, 0), nqC(70, 40, 20, 0));
        };

    // Tapis marocain
    auto nqDessinerTapis = [&]()
        {
            const float x0 = 3.1f, x1 = 6.1f, y0 = 3.3f, y1 = 5.8f, z = 0.4f;
            nqOmbre(x0, x1, y0, y1, 2.f);
            nqPlanSol(x0, x1, y0, y1, z, nqC(190, 90, 62));
            nqPlanSol(x0 + 0.14f, x1 - 0.14f, y0 + 0.14f, y1 - 0.14f, z, nqC(242, 228, 198));
            nqPlanSol(x0 + 0.24f, x1 - 0.24f, y0 + 0.24f, y1 - 0.24f, z, nqC(58, 124, 130));
            nqPlanSol(x0 + 0.32f, x1 - 0.32f, y0 + 0.32f, y1 - 0.32f, z, nqC(242, 228, 198));
            const float cx = (x0 + x1) / 2.f, cy = (y0 + y1) / 2.f;
            nqQuad(nqIso(cx, cy - 0.7f, z), nqIso(cx + 1.0f, cy, z), nqIso(cx, cy + 0.7f, z), nqIso(cx - 1.0f, cy, z), nqC(196, 96, 66));
            nqQuad(nqIso(cx, cy - 0.45f, z), nqIso(cx + 0.65f, cy, z), nqIso(cx, cy + 0.45f, z), nqIso(cx - 0.65f, cy, z), nqC(58, 124, 130));
            nqQuad(nqIso(cx, cy - 0.2f, z), nqIso(cx + 0.3f, cy, z), nqIso(cx, cy + 0.2f, z), nqIso(cx - 0.3f, cy, z), nqC(236, 196, 92));
            const float coins[4][2] = { {x0 + 0.5f, y0 + 0.5f}, {x1 - 0.5f, y0 + 0.5f}, {x1 - 0.5f, y1 - 0.5f}, {x0 + 0.5f, y1 - 0.5f} };
            for (int i = 0; i < 4; i++)
                nqQuad(nqIso(coins[i][0], coins[i][1] - 0.16f, z), nqIso(coins[i][0] + 0.2f, coins[i][1], z),
                    nqIso(coins[i][0], coins[i][1] + 0.16f, z), nqIso(coins[i][0] - 0.2f, coins[i][1], z), nqC(196, 96, 66));
            for (int i = 0; i < 12; i++)   // franges
            {
                const float f = y0 + 0.1f + i * (y1 - y0 - 0.2f) / 11.f;
                nqLigne(nqIso(x1, f, z), nqIso(x1 + 0.14f, f, z), 1.2f, nqC(236, 222, 190));
                nqLigne(nqIso(x0, f, z), nqIso(x0 - 0.14f, f, z), 1.2f, nqC(236, 222, 190));
            }
        };

    // Faisceau de lumiere naturelle qui entre par la fenetre (plus fort quand elle est ouverte)
    auto nqDessinerLumiere = [&](float ou)
        {
            const float a = 26.f + 70.f * ou;
            nqQuad4(nqIso(5.15f, 0.3f, 0.5f), nqIso(7.25f, 0.3f, 0.5f), nqIso(8.0f, 3.4f, 0.5f), nqIso(6.15f, 3.4f, 0.5f),
                nqC(255, 244, 196, static_cast<int>(a)), nqC(255, 244, 196, static_cast<int>(a)),
                nqC(255, 244, 196, static_cast<int>(a * 0.25f)), nqC(255, 244, 196, static_cast<int>(a * 0.25f)));
        };

    // Poussiere qui s'efface progressivement
    auto nqDessinerSaletes = [&](int typeVoulu)
        {
            for (const NqZone& z : nqZones)
                // MODIF : chaque zone dessine sa poussiere
                z.dessiner(typeVoulu, nqIso, nqEll);
        };

    // Murs : volumes + faces interieures degradees + frise zellige
    auto nqDessinerMurs = [&]()
        {
            const sf::Color cap = nqC(214, 198, 170);
            nqBoite(nqIso, -0.35f, 0.f, -0.35f, 8.f, 0.f, NQ_HM, cap, nqC(240, 226, 200), nqC(178, 160, 132));
            nqBoite(nqIso, -0.35f, 8.f, -0.35f, 0.f, 0.f, NQ_HM, cap, nqC(178, 160, 132), nqC(244, 232, 208));
            // faces interieures : creme, plus claire cote fenetre
            nqQuadG(nqIso(0.f, 0.f, 0.f), nqIso(0.f, 8.f, 0.f), nqIso(0.f, 8.f, NQ_HM), nqIso(0.f, 0.f, NQ_HM),
                nqC(232, 214, 184), nqC(248, 238, 216));
            nqQuadG(nqIso(0.f, 0.f, 0.f), nqIso(8.f, 0.f, 0.f), nqIso(8.f, 0.f, NQ_HM), nqIso(0.f, 0.f, NQ_HM),
                nqC(240, 224, 196), nqC(252, 244, 224));
            // ombre douce dans l'angle
            nqQuad4(nqIso(0.f, 0.f, 0.f), nqIso(0.f, 0.9f, 0.f), nqIso(0.f, 0.9f, NQ_HM), nqIso(0.f, 0.f, NQ_HM),
                nqC(90, 60, 30, 46), nqC(90, 60, 30, 0), nqC(90, 60, 30, 0), nqC(90, 60, 30, 46));
            nqQuad4(nqIso(0.f, 0.f, 0.f), nqIso(0.9f, 0.f, 0.f), nqIso(0.9f, 0.f, NQ_HM), nqIso(0.f, 0.f, NQ_HM),
                nqC(90, 60, 30, 46), nqC(90, 60, 30, 0), nqC(90, 60, 30, 0), nqC(90, 60, 30, 46));
            // lambris zellige (motif marocain discret) au bas des deux murs
            const sf::Color teal = nqC(52, 126, 132), creme = nqC(244, 234, 208), terre = nqC(196, 100, 70), or2 = nqC(220, 178, 78);
            for (int i = 0; i < 16; i++)
            {
                const float a = i * 0.5f, b = a + 0.5f;
                const bool pair = (i % 2 == 0);
                nqQuad(nqIso(0.f, a, 0.f), nqIso(0.f, b, 0.f), nqIso(0.f, b, 24.f), nqIso(0.f, a, 24.f), pair ? teal : creme);
                nqQuad(nqIso(0.f, a + 0.25f, 2.f), nqIso(0.f, b - 0.05f, 12.f), nqIso(0.f, a + 0.25f, 22.f), nqIso(0.f, a + 0.05f, 12.f), pair ? creme : terre);
                nqQuad(nqIso(a, 0.f, 0.f), nqIso(b, 0.f, 0.f), nqIso(b, 0.f, 24.f), nqIso(a, 0.f, 24.f), pair ? creme : teal);
                nqQuad(nqIso(a + 0.25f, 0.f, 2.f), nqIso(b - 0.05f, 0.f, 12.f), nqIso(a + 0.25f, 0.f, 22.f), nqIso(a + 0.05f, 0.f, 12.f), pair ? terre : creme);
            }
            nqPlanX(0.f, 0.f, 8.f, 24.f, 26.5f, or2);
            nqPlanY(0.f, 0.f, 8.f, 24.f, 26.5f, or2);
            nqPlanX(0.f, 0.f, 8.f, 0.f, 1.6f, nqC(150, 104, 62));
            nqPlanY(0.f, 0.f, 8.f, 0.f, 1.6f, nqC(150, 104, 62));
        };

    // Porte (mur gauche) et horloge (mur droit)
    auto nqDessinerPorteEtDeco = [&](float now)
        {
            // porte
            nqPlanX(0.f, 5.35f, 6.85f, 0.f, 132.f, nqC(176, 124, 80));
            nqPlanX(0.f, 5.45f, 6.75f, 4.f, 126.f, nqC(206, 154, 100));
            nqPlanX(0.f, 5.55f, 6.65f, 12.f, 62.f, nqC(190, 138, 90));
            nqPlanX(0.f, 5.55f, 6.65f, 72.f, 118.f, nqC(190, 138, 90));
            const sf::Vector2f p = nqIso(0.f, 6.62f, 62.f);
            nqEll(p.x, p.y, 3.4f, 2.8f, nqC(226, 184, 80), 10);
            nqPlanX(0.f, 5.9f, 6.3f, 90.f, 108.f, nqC(52, 126, 132, 220));
            // horloge
            std::vector<sf::Vector2f> cadran;
            for (int i = 0; i < 20; i++)
            {
                const float a = 6.2831853f * i / 20.f;
                cadran.push_back(nqIso(3.7f + 0.17f * std::cos(a), 0.f, 140.f + 12.f * std::sin(a)));
            }
            std::vector<sf::Vector2f> cadranBord;
            for (int i = 0; i < 20; i++)
            {
                const float a = 6.2831853f * i / 20.f;
                cadranBord.push_back(nqIso(3.7f + 0.2f * std::cos(a), 0.f, 140.f + 14.f * std::sin(a)));
            }
            nqPoly(cadranBord, nqC(156, 108, 64));
            nqPoly(cadran, nqC(250, 246, 232));
            const float h = now * 0.05f, m = now * 0.6f;
            nqLigne(nqIso(3.7f, 0.f, 140.f), nqIso(3.7f + 0.1f * std::sin(h), 0.f, 140.f + 7.f * std::cos(h)), 1.6f, nqC(60, 50, 40));
            nqLigne(nqIso(3.7f, 0.f, 140.f), nqIso(3.7f + 0.14f * std::sin(m), 0.f, 140.f + 10.f * std::cos(m)), 1.1f, nqC(60, 50, 40));
        };

    // Etageres murales (mur gauche) avec decor
    auto nqDessinerEtageres = [&]()
        {
            nqBois(0.f, 0.62f, 0.8f, 3.7f, 98.f, 101.5f, nqC(222, 178, 122));
            nqBois(0.f, 0.5f, 1.2f, 3.3f, 128.f, 131.f, nqC(222, 178, 122));
            // equerres
            nqBois(0.f, 0.08f, 1.0f, 1.08f, 88.f, 98.f, nqC(196, 150, 100));
            nqBois(0.f, 0.08f, 3.4f, 3.48f, 88.f, 98.f, nqC(196, 150, 100));
            // decor etagere basse : vase, cadre photo, petit livre decoratif
            nqCyl(0.3f, 1.25f, 0.13f, 101.5f, 122.f, nqC(60, 130, 138), nqC(52, 116, 124), nqC(30, 70, 76));
            nqPlanX(0.04f, 3.55f, 3.95f, 101.5f, 124.f, nqC(150, 104, 62));
            nqPlanX(0.05f, 3.58f, 3.92f, 104.f, 121.f, nqC(240, 226, 200));
            nqPlanX(0.06f, 3.62f, 3.88f, 108.f, 118.f, nqC(120, 176, 190));
            // etagere haute : plante + lanterne marocaine
            nqCyl(0.28f, 1.9f, 0.14f, 131.f, 144.f, nqC(150, 100, 70), nqC(190, 120, 84), nqC(60, 40, 30));
            const sf::Vector2f t = nqIso(0.28f, 1.9f, 146.f);
            for (int i = 0; i < 6; i++)
            {
                const float a = 6.2831853f * i / 6.f;
                nqEll(t.x + 11.f * std::cos(a), t.y - 8.f + 6.f * std::sin(a), 7.f, 3.f, nqC(70 + i * 4, 150 + i * 5, 90), 8);
            }
            nqBois(0.14f, 0.44f, 2.55f, 2.85f, 131.f, 134.f, nqC(214, 170, 80));
            nqBoite(nqIso, 0.18f, 0.40f, 2.59f, 2.81f, 134.f, 150.f, nqC(236, 200, 120), nqC(212, 172, 84), nqC(52, 126, 132));
            nqBois(0.14f, 0.44f, 2.55f, 2.85f, 150.f, 153.f, nqC(214, 170, 80));
        };

    // Fenetre (mur droit) : ciel, battants qui s'ouvrent, rideaux qui bougent
    auto nqDessinerFenetre = [&](float now, float ou)
        {
            nqPlanY(0.f, 5.1f, 7.3f, 56.f, 138.f, nqC(246, 240, 228));
            nqQuadG(nqIso(5.25f, 0.f, 64.f), nqIso(7.15f, 0.f, 64.f), nqIso(7.15f, 0.f, 130.f), nqIso(5.25f, 0.f, 130.f),
                nqMel(nqC(206, 230, 244), nqC(238, 250, 254), ou), nqMel(nqC(150, 202, 236), nqC(104, 180, 240), ou));
            const sf::Vector2f so = nqIso(6.75f, 0.f, 116.f);
            nqEll(so.x, so.y, 15.f, 15.f, nqC(255, 240, 170, 90));
            nqEll(so.x, so.y, 8.f, 8.f, nqC(255, 236, 140, 230));
            const sf::Vector2f nu = nqIso(5.9f, 0.f, 92.f);
            nqEll(nu.x, nu.y, 14.f, 5.f, nqC(255, 255, 255, 220));
            nqEll(nu.x + 9.f, nu.y - 3.f, 10.f, 4.5f, nqC(255, 255, 255, 220));
            // battants : charniere sur les bords exterieurs, ils s'ouvrent vers la chambre
            const float th = ou * 1.15f, w = 0.95f;
            for (int c = 0; c < 2; c++)
            {
                const float xh = c == 0 ? 5.25f : 7.15f, sg = c == 0 ? 1.f : -1.f;
                const float xf = xh + sg * w * std::cos(th), yf = w * std::sin(th);
                const sf::Vector2f a = nqIso(xh, 0.f, 64.f), b = nqIso(xf, yf, 64.f), cc = nqIso(xf, yf, 130.f), d = nqIso(xh, 0.f, 130.f);
                nqQuad(a, b, cc, d, nqC(214, 236, 248, 70));
                const sf::Color fr = nqC(246, 240, 228);
                nqLigne(a, b, 3.f, fr); nqLigne(b, cc, 3.f, fr); nqLigne(cc, d, 3.f, fr); nqLigne(d, a, 3.f, fr);
                nqLigne(nqIso(xh, 0.f, 97.f), nqIso(xf, yf, 97.f), 2.f, fr);
            }
            nqBois(5.0f, 7.4f, 0.f, 0.3f, 52.f, 56.f, nqC(240, 232, 214));
            // rideaux (se balancent legerement quand la fenetre est ouverte)
            for (int cote = 0; cote < 2; cote++)
            {
                const float x0 = cote == 0 ? 4.7f : 6.85f, x1 = cote == 0 ? 5.55f : 7.7f;
                for (int k = 0; k < 4; k++)
                {
                    const float xa = x0 + (x1 - x0) * k / 4.f, xb = x0 + (x1 - x0) * (k + 1) / 4.f;
                    auto bas = [&](float x, int kk) -> sf::Vector2f
                        {
                            const float s = ou * (0.07f + 0.17f * (0.5f + 0.5f * std::sin(now * 1.7f + kk * 0.9f + cote * 1.7f)));
                            return nqIso(x + ou * 0.06f * std::sin(now * 1.3f + kk), 0.06f + s, 44.f);
                        };
                    const sf::Color c1 = (k % 2 == 0) ? nqC(232, 176, 124) : nqC(214, 154, 104);
                    nqQuadG(nqIso(xa, 0.06f, 144.f), nqIso(xb, 0.06f, 144.f), bas(xb, k + 1), bas(xa, k), c1, nqMul(c1, 0.8f));
                }
            }
            nqLigne(nqIso(4.55f, 0.06f, 147.f), nqIso(7.85f, 0.06f, 147.f), 3.f, nqC(130, 88, 54));
            const sf::Vector2f f1 = nqIso(4.55f, 0.06f, 147.f), f2 = nqIso(7.85f, 0.06f, 147.f);
            nqEll(f1.x, f1.y, 4.f, 4.f, nqC(220, 178, 78), 10);
            nqEll(f2.x, f2.y, 4.f, 4.f, nqC(220, 178, 78), 10);
        };

    // Lit : cadre, matelas, drap, couverture (si replacee)
    auto nqDessinerLit = [&]()
        {
            nqOmbre(0.f, 2.2f, 0.4f, 4.2f, 60.f);
            nqBois(0.f, 2.2f, 0.4f, 4.2f, 0.f, 14.f, nqC(214, 174, 120));
            nqBois(0.f, 2.2f, 0.4f, 0.62f, 14.f, 64.f, nqC(222, 182, 126));
            nqQuad(nqIso(1.1f, 0.62f, 54.f), nqIso(1.5f, 0.62f, 40.f), nqIso(1.1f, 0.62f, 26.f), nqIso(0.7f, 0.62f, 40.f), nqC(52, 126, 132));
            nqQuad(nqIso(1.1f, 0.62f, 49.f), nqIso(1.3f, 0.62f, 40.f), nqIso(1.1f, 0.62f, 31.f), nqIso(0.9f, 0.62f, 40.f), nqC(236, 196, 92));
            nqBoite(nqIso, 0.05f, 2.15f, 0.62f, 4.0f, 14.f, 28.f, nqC(172, 214, 218), nqC(150, 194, 198), nqC(126, 170, 176));
            nqPlanSol(0.05f, 2.15f, 1.7f, 2.05f, 28.1f, nqC(242, 248, 248));
            // couverture placee sur le lit
            for (const NqObj& o : nqObjs)
            {
                if (!o.estCouvertureSurLit()) continue;
                nqBoite(nqIso, 0.f, 2.25f, 1.9f, 4.28f, 14.f, 31.f, nqC(208, 110, 76), nqC(186, 92, 60), nqC(160, 74, 48));
                nqPlanSol(0.f, 2.25f, 1.9f, 2.3f, 31.1f, nqC(236, 156, 118));
                for (int i = 0; i < 3; i++)
                    nqPlanSol(0.f, 2.25f, 2.7f + 0.6f * i, 2.84f + 0.6f * i, 31.1f, nqC(244, 228, 194));
                nqQuad(nqIso(1.12f, 2.6f, 31.2f), nqIso(1.5f, 3.2f, 31.2f), nqIso(1.12f, 3.8f, 31.2f), nqIso(0.74f, 3.2f, 31.2f), nqC(236, 196, 92));
                nqQuad(nqIso(1.12f, 2.9f, 31.3f), nqIso(1.32f, 3.2f, 31.3f), nqIso(1.12f, 3.5f, 31.3f), nqIso(0.92f, 3.2f, 31.3f), nqC(52, 126, 132));
            }
        };

    auto nqDessinerArmoire = [&]()
        {
            nqOmbre(2.8f, 4.6f, 0.f, 0.95f, 135.f);
            nqBois(2.8f, 4.6f, 0.f, 0.95f, 0.f, 135.f, nqC(226, 190, 136));
            nqBois(2.74f, 4.66f, -0.02f, 1.02f, 135.f, 141.f, nqC(204, 166, 112));
            nqBois(2.76f, 4.64f, 0.f, 1.0f, 0.f, 7.f, nqC(196, 156, 104));
            for (int p = 0; p < 2; p++)
            {
                const float xa = p == 0 ? 2.88f : 3.74f, xb = p == 0 ? 3.66f : 4.52f, cx = (xa + xb) / 2.f;
                nqPlanY(0.96f, xa, xb, 12.f, 128.f, nqC(204, 166, 112));
                nqPlanY(0.96f, xa + 0.07f, xb - 0.07f, 19.f, 121.f, nqC(230, 196, 142));
                nqQuad(nqIso(cx, 0.96f, 98.f), nqIso(cx + 0.24f, 0.96f, 72.f), nqIso(cx, 0.96f, 46.f), nqIso(cx - 0.24f, 0.96f, 72.f), nqC(220, 176, 84));
                nqQuad(nqIso(cx, 0.96f, 92.f), nqIso(cx + 0.19f, 0.96f, 72.f), nqIso(cx, 0.96f, 52.f), nqIso(cx - 0.19f, 0.96f, 72.f), nqC(52, 126, 132));
                nqQuad(nqIso(cx, 0.96f, 82.f), nqIso(cx + 0.09f, 0.96f, 72.f), nqIso(cx, 0.96f, 62.f), nqIso(cx - 0.09f, 0.96f, 72.f), nqC(244, 232, 206));
            }
            nqPlanY(0.97f, 3.6f, 3.65f, 58.f, 82.f, nqC(214, 170, 80));
            nqPlanY(0.97f, 3.75f, 3.8f, 58.f, 82.f, nqC(214, 170, 80));
        };

    auto nqDessinerPanier = [&]()
        {
            nqOmbre(3.16f, 3.84f, 1.56f, 2.24f, 38.f);
            nqCyl(3.5f, 1.9f, 0.34f, 0.f, 38.f, nqC(214, 176, 116), nqC(198, 152, 94), nqC(92, 64, 42));
            const sf::Vector2f b = nqIso(3.5f, 1.9f, 0.f);
            const float rx = 0.34f * 1.4142f * NQ_TW;
            for (int i = 1; i <= 3; i++)
                nqLigne({ b.x - rx, b.y - 9.f * i + 4.f }, { b.x + rx, b.y - 9.f * i + 4.f }, 1.4f, nqC(120, 80, 44, 90));
            int n = 0;
            const sf::Vector2f t = nqIso(3.5f, 1.9f, 38.f);
            for (const NqObj& o : nqObjs)
            {
                if (!o.estRangeDans(NQ_D_PANIER)) continue;
                sf::Color c = o.couleurDansPanier();
                nqEll(t.x - 9.f + 9.f * n, t.y - 2.f - (n % 2) * 3.f, 10.f, 6.f, c, 12);
                nqEll(t.x - 9.f + 9.f * n, t.y - 3.f - (n % 2) * 3.f, 5.f, 2.5f, nqMul(c, 1.12f), 10);
                n++;
            }
        };

    auto nqDessinerBureau = [&]()
        {
            nqOmbre(4.9f, 7.7f, 0.f, 1.6f, 63.f);
            const sf::Color bois = nqC(232, 198, 146);
            nqPlanY(0.25f, 5.1f, 6.9f, 12.f, 58.f, nqC(184, 144, 96));
            nqBois(4.95f, 5.1f, 0.05f, 0.2f, 0.f, 58.f, nqC(206, 168, 116));
            nqBois(6.9f, 7.7f, 0.02f, 1.58f, 0.f, 58.f, nqC(214, 178, 124));
            for (int i = 0; i < 3; i++)
            {
                const float z0 = 5.f + i * 17.f;
                nqPlanY(1.585f, 6.95f, 7.65f, z0, z0 + 14.f, nqC(236, 204, 152));
                nqPlanY(1.59f, 7.2f, 7.4f, z0 + 6.f, z0 + 8.f, nqC(214, 170, 80));
            }
            nqBois(4.95f, 5.1f, 1.4f, 1.55f, 0.f, 58.f, nqC(206, 168, 116));
            nqBoite(nqIso, 4.9f, 7.7f, 0.f, 1.6f, 58.f, 63.f, bois, nqMul(bois, 0.86f), nqMul(bois, 0.7f));
            // accessoires fixes : lampe, bac a cahiers, pot a crayons
            nqBois(5.9f, 6.7f, 0.05f, 0.4f, 63.f, 65.2f, nqC(150, 106, 66));
            nqPlanSol(5.95f, 6.65f, 0.08f, 0.37f, 65.3f, nqC(202, 164, 114));
            const sf::Vector2f lb = nqIso(7.5f, 0.2f, 63.f), lt = nqIso(7.5f, 0.2f, 98.f);
            nqEll(lb.x, lb.y, 9.f, 4.5f, nqC(60, 70, 80));
            nqLigne(lb, lt, 2.6f, nqC(70, 80, 92));
            nqEll(lb.x, lb.y + 4.f, 34.f, 12.f, nqC(255, 236, 160, 26));
            nqQuad({ lt.x - 8.f, lt.y }, { lt.x + 8.f, lt.y }, { lt.x + 15.f, lt.y + 14.f }, { lt.x - 15.f, lt.y + 14.f }, nqC(52, 126, 132));
            nqQuad({ lt.x - 5.f, lt.y + 3.f }, { lt.x + 3.f, lt.y + 3.f }, { lt.x + 5.f, lt.y + 12.f }, { lt.x - 8.f, lt.y + 12.f }, nqC(90, 170, 176));
            nqCyl(5.2f, 0.25f, 0.16f, 63.f, 86.f, nqC(60, 130, 138), nqC(52, 116, 124), nqC(24, 50, 56));
            const sf::Vector2f pt = nqIso(5.2f, 0.25f, 86.f);
            int n = 0;
            for (const NqObj& o : nqObjs)
            {
                if (!o.estRangeDans(NQ_D_POT)) continue;
                const sf::Color c = o.couleurDansPot();
                nqLigne({ pt.x + (n - 1) * 3.f, pt.y + 2.f }, { pt.x + (n - 1) * 7.f, pt.y - 15.f - 2.f * n }, 2.6f, c);
                nqEll(pt.x + (n - 1) * 7.f, pt.y - 16.f - 2.f * n, 2.2f, 2.2f, nqMul(c, 0.6f), 8);
                n++;
            }
            nqDessinerSaletes(1);
        };

    auto nqDessinerChaise = [&]()
        {
            nqOmbre(5.9f, 6.7f, 1.8f, 2.6f, 68.f);
            const sf::Color b = nqC(214, 160, 100);
            nqBois(5.9f, 6.0f, 1.8f, 1.9f, 0.f, 30.f, b);
            nqBois(6.6f, 6.7f, 1.8f, 1.9f, 0.f, 30.f, b);
            nqBois(5.9f, 6.7f, 1.8f, 2.6f, 30.f, 34.f, b);
            nqBois(5.95f, 6.65f, 1.85f, 2.55f, 34.f, 37.f, nqC(70, 150, 156));
            nqBois(5.9f, 6.0f, 2.5f, 2.6f, 0.f, 30.f, b);
            nqBois(6.6f, 6.7f, 2.5f, 2.6f, 0.f, 30.f, b);
            nqBois(5.9f, 6.7f, 2.5f, 2.6f, 37.f, 70.f, b);
            nqPlanY(2.61f, 5.98f, 6.62f, 44.f, 64.f, nqC(70, 150, 156));
        };

    auto nqDessinerTable = [&]()
        {
            nqOmbre(2.6f, 3.6f, 5.7f, 6.6f, 44.f);
            const sf::Color b = nqC(226, 186, 130);
            nqBois(2.62f, 2.72f, 5.72f, 5.82f, 0.f, 38.f, b);
            nqBois(3.48f, 3.58f, 5.72f, 5.82f, 0.f, 38.f, b);
            nqBois(2.62f, 2.72f, 6.48f, 6.58f, 0.f, 38.f, b);
            nqBois(3.48f, 3.58f, 6.48f, 6.58f, 0.f, 38.f, b);
            nqBois(2.6f, 3.6f, 5.7f, 6.6f, 38.f, 41.5f, nqC(236, 200, 146));
            nqBois(2.75f, 3.45f, 5.85f, 6.45f, 41.5f, 44.f, nqC(160, 112, 72));
            nqPlanSol(2.8f, 3.4f, 5.9f, 6.4f, 44.1f, nqC(204, 164, 114));
            nqBois(2.68f, 2.75f, 6.05f, 6.25f, 41.5f, 46.f, nqC(130, 90, 56));
            nqBois(3.45f, 3.52f, 6.05f, 6.25f, 41.5f, 46.f, nqC(130, 90, 56));
        };

    auto nqDessinerPoubelle = [&]()
        {
            nqOmbre(6.87f, 7.53f, 2.17f, 2.83f, 34.f);
            nqCyl(7.2f, 2.5f, 0.33f, 0.f, 34.f, nqC(150, 196, 170), nqC(88, 140, 110), nqC(40, 62, 50));
            const sf::Vector2f b = nqIso(7.2f, 2.5f, 0.f);
            const float rx = 0.33f * 1.4142f * NQ_TW;
            nqQuad({ b.x - rx, b.y - 22.f }, { b.x + rx, b.y - 22.f }, { b.x + rx, b.y - 14.f }, { b.x - rx, b.y - 14.f }, nqC(60, 110, 84, 160));
            const sf::Vector2f t = nqIso(7.2f, 2.5f, 34.f);
            int n = 0;
            for (const NqObj& o : nqObjs)
            {
                if (!o.estRangeDans(NQ_D_POUBELLE)) continue;
                const sf::Color c = o.couleurDansPoubelle();
                const float px = t.x + ((n % 3) - 1) * 8.f, py = t.y - 1.f - (n / 3) * 4.f;
                nqEll(px, py, 6.f, 4.f, c, 10);
                nqEll(px - 1.f, py - 1.f, 3.f, 2.f, nqMul(c, 0.88f), 8);
                n++;
            }
        };

    // Objets (hors main) : tries de l'arriere vers l'avant
    auto nqDessinerObjets = [&]()
        {
            std::vector<int> ordre;
            for (int i = 0; i < static_cast<int>(nqObjs.size()); i++)
            {
                if (!nqObjs[static_cast<std::size_t>(i)].estVisibleSurScene()) continue;
                ordre.push_back(i);
            }
            std::sort(ordre.begin(), ordre.end(), [&](int a, int b)
                {
                    const NqObj& u = nqObjs[static_cast<std::size_t>(a)];
                    const NqObj& v = nqObjs[static_cast<std::size_t>(b)];
                    return u.profondeur() < v.profondeur();
                });
            for (int i : ordre)
            {
                const NqObj& o = nqObjs[static_cast<std::size_t>(i)];
                // MODIF : l'objet transmet son apparence a la fonction de dessin
                o.dessinerEnPlace(nqPosObjet(o), nqDessinerObjet);
            }
        };

    auto nqPolyZone = [&](const NqZone& z) -> std::vector<sf::Vector2f>
        {
            return z.polygone(nqIso, nqHull);
        };
    auto nqAccepte = [&](const NqObj& o, int id) -> bool
        {
            return nqDests[static_cast<std::size_t>(id)].accepte(o);
        };

    // Scene complete (fond, chambre, objets, surbrillances, voile de lumiere)
    auto nqDessinerScene = [&](float now)
        {
            nqCible = &nqMesh;
            nqMesh.clear();
            const float ou = nqOuverture(now);
            // fond de l'ecran
            nqQuadG({ 0.f, 0.f }, { 1000.f, 0.f }, { 1000.f, 650.f }, { 0.f, 650.f }, nqC(72, 110, 122), nqC(34, 60, 72));
            nqEll(500.f, 330.f, 400.f, 270.f, nqC(255, 236, 190, 22), 36);
            window.draw(nqMesh);          // fond : non zoome
            nqMesh.clear();

            nqDessinerSol();
            nqDessinerTapis();
            nqDessinerLumiere(ou);
            nqDessinerMurs();
            nqDessinerEtageres();
            nqDessinerPorteEtDeco(now);
            nqDessinerFenetre(now, ou);
            nqDessinerLit();
            nqDessinerArmoire();
            nqDessinerPanier();
            nqDessinerBureau();
            nqDessinerChaise();
            nqDessinerTable();
            nqDessinerPoubelle();
            nqDessinerObjets();

            // surbrillances : objet sous la main, zone a frotter, destinations valides
            const float pulse = 0.5f + 0.5f * std::sin(now * 6.f);
            if (!nqToutFini && !stageTermine)
            {
                if (nqTenu < 0)
                {
                    const int h = nqTrouver(nqPointeurM);
                    if (h >= 0)
                    {
                        const NqObj& o = nqObjs[static_cast<std::size_t>(h)];
                        const sf::Vector2f a = nqPosObjet(o);
                        o.surligner(a, [&](float cx, float cy, float rx, float ry)
                            { nqAnneau(cx, cy, rx, ry, 2.6f, nqC(255, 226, 110, static_cast<int>(150 + 90 * pulse))); });
                    }
                    else if (!nqFenetreOuverte && nqDansPoly(nqPointeurM, nqPolyFenetre))
                        nqContour(nqPolyFenetre, 3.f, nqC(255, 226, 110, static_cast<int>(150 + 90 * pulse)));
                    else
                        for (const NqZone& z : nqZones)
                            if (!z.estNettoyee() && nqDansPoly(nqPointeurM, nqPolyZone(z)))
                            {
                                nqContour(nqPolyZone(z), 2.f, nqC(255, 240, 160, static_cast<int>(70 + 60 * pulse)));
                                break;
                            }
                }
                else
                {
                    const NqObj& o = nqObjs[static_cast<std::size_t>(nqTenu)];
                    for (int id = 0; id < NQ_D_NB; id++)
                        if (nqAccepte(o, id))
                        {
                            nqDests[static_cast<std::size_t>(id)].surligner([&](const std::vector<sf::Vector2f>& poly)
                                {
                                    nqPoly(poly, nqC(255, 230, 120, 28));
                                    nqContour(poly, 2.6f, nqC(255, 226, 110, static_cast<int>(110 + 120 * pulse)));
                                });
                        }
                }
            }
            // etincelles de reussite
            for (const NqPart& p : nqParts)
                // MODIF : chaque etincelle calcule sa trajectoire
                p.dessiner(now, [&](sf::Vector2f c, float r, sf::Color col, float u)
                    {
                        nqQuad({ c.x, c.y - r }, { c.x + r, c.y }, { c.x, c.y + r }, { c.x - r, c.y },
                            nqAlpha(col, 255.f * (1.f - u)));
                    });
            // voile : air confine (sombre) tant que la fenetre est fermee, chaleur du soleil ensuite
            const std::vector<sf::Vector2f> sil = nqHull({ nqIso(-0.35f, -0.35f, NQ_HM), nqIso(8.f, -0.35f, NQ_HM),
                nqIso(-0.35f, 8.f, NQ_HM), nqIso(8.f, 8.f, -14.f), nqIso(8.f, -0.35f, -14.f), nqIso(-0.35f, 8.f, -14.f) });
            nqPoly(sil, nqC(44, 54, 96, static_cast<int>((1.f - ou) * 44.f)));
            nqPoly(sil, nqC(255, 236, 180, static_cast<int>(ou * 20.f)));
            sf::RenderStates etats;       // la chambre est dessinee zoomee
            etats.transform.translate(sf::Vector2f(NQ_PX + NQ_DX, NQ_PY + NQ_DY));
            etats.transform.scale(sf::Vector2f(NQ_ZOOM, NQ_ZOOM));
            etats.transform.translate(sf::Vector2f(-NQ_PX, -NQ_PY));
            window.draw(nqMesh, etats);
        };

    // ========================================================================
    // NQIYA : MESSAGES, ACTIONS, CLIC ET MISE A JOUR (main existante uniquement)
    // ========================================================================
    sf::String nqMsgSub;                   // 2e ligne du message (conseil educatif)

    auto nqMessage = [&](const sf::String& m, int type, float now, const sf::String& sub = sf::String())
        {
            nqMsg = m; nqMsgSub = sub; nqMsgType = type; nqMsgT0 = now;
        };
    auto nqEtincelles = [&](sf::Vector2f pos, int n, sf::Color col, float now)
        {
            for (int i = 0; i < n; i++)
            {
                const float a = 6.2831853f * nqAlea(), sp = 30.f + 70.f * nqAlea();
                // valeurs aleatoires tirees une par une pour garder le meme ordre qu'avant
                const sf::Vector2f vit(std::cos(a) * sp, std::sin(a) * sp - 40.f);
                const float dur = 0.5f + 0.5f * nqAlea();
                const float taille = 3.f + 3.f * nqAlea();
                nqParts.push_back(NqPart(pos, vit, now, dur, (i % 3 == 0) ? nqC(255, 255, 255) : col, taille));
            }
        };
    // Une action reussie : +1, etincelles, message ; la fin d'une mission affiche un conseil
    auto nqAction = [&](int m, sf::Vector2f pos, const sf::String& msg, float now)
        {
            nqMissionCourante = m;
            nqEtincelles(pos, 12, nqC(255, 214, 80), now);
            nqFlots.push_back(NqFlot{ nqVersEcran(pos) + sf::Vector2f(0.f, -24.f), now, sf::String(L"+1"), nqC(255, 226, 110) });
            if (nqEtatMission(m) == 2 && !nqMissionFinie[m])
            {
                nqMissionFinie[m] = true;
                nqMissionFinieT[m] = now;
                nqMessage(sf::String(L"MISSION TERMIN\u00C9E : ") + sf::String(NQ_TITRE[m]), 1, now, sf::String(NQ_CONSEIL[m]));
            }
            else
                nqMessage(msg, 1, now);
        };

    auto reinitialiserNqiya = [&]()
        {
            nqCreer();
            nqTenu = -1; nqMissionCourante = 0;
            nqFenetreOuverte = false; nqFenetreT0 = -100.f;
            nqToutFini = false; nqToutFiniT = 0.f; nqTempsFin = 0.f;
            stageTermine = false;
            for (int m = 0; m < NQ_NB_MISSIONS; m++) { nqMissionFinie[m] = false; nqMissionFinieT[m] = -100.f; }
            nqPointeur = nqPointeurPrec = sf::Vector2f(500.f, 400.f);
            nqPointeurM = nqVersMonde(nqPointeur);
            chronoStage.restart();
            nqMessage(sf::String(L"Bienvenue ! Utilise la main pour nettoyer et ranger la chambre."), 3, 0.f);
        };
    reinitialiserNqiya();

    // Clic gauche : ramasser un objet, le deposer, ou ouvrir la fenetre
    auto nqClic = [&](sf::Vector2f pEcran)
        {
            const sf::Vector2f p = nqVersMonde(pEcran);      // tous les tests se font dans le repere de la scene
            if (stageTermine || nqToutFini) return;
            const float now = chronoStage.getElapsedTime().asSeconds();
            if (nqTenu < 0)
            {
                const int h = nqTrouver(p);
                if (h >= 0)
                {
                    NqObj& o = nqObjs[static_cast<std::size_t>(h)];
                    // MODIF : l'objet change lui-meme d'etat
                    o.prendre();
                    nqTenu = h;
                    o.devenirMissionCourante(nqMissionCourante);
                    nqEtincelles(nqPosObjet(o), 4, nqC(255, 226, 110), now);
                    nqMessage(sf::String(L"Tu tiens : ") + o.nom() + sf::String(L". D\u00E9pose-le ") + o.ouDeposer() + sf::String(L"."), 3, now);
                    return;
                }
                if (!nqFenetreOuverte && nqDansPoly(p, nqPolyFenetre))
                {
                    nqFenetreOuverte = true;
                    nqFenetreT0 = now;
                    nqAction(4, p, sf::String(L"La fen\u00EAtre s'ouvre : l'air frais entre dans la chambre !"), now);
                }
                return;
            }
            // depot de l'objet tenu
            NqObj& o = nqObjs[static_cast<std::size_t>(nqTenu)];
            int cible = -1;
            for (int id = 0; id < NQ_D_NB; id++)
                if (nqDests[static_cast<std::size_t>(id)].contient(p, nqDansPoly)) { cible = id; break; }
            if (cible < 0)
            {
                nqMessage(sf::String(L"Pas ici ! D\u00E9pose-le ") + o.ouDeposer() + sf::String(L"."), 2, now);
                return;
            }
            if (!nqAccepte(o, cible))
            {
                sf::String refus = sf::String(L"Ce n'est pas le bon endroit. D\u00E9pose-le ") + o.ouDeposer() + sf::String(L".");
                const NqDest& d = nqDests[static_cast<std::size_t>(cible)];
                if (cible == NQ_D_POUBELLE) refus = sf::String(L"\u00C7a ne se jette pas : d\u00E9pose-le ") + o.ouDeposer() + sf::String(L".");
                else if (cible == NQ_D_ARMOIRE && o.appartientA(3)) refus = sf::String(L"Ce v\u00EAtement est sale : mets-le dans le panier \u00E0 linge.");
                else if (cible == NQ_D_PANIER && o.appartientA(3)) refus = sf::String(L"Ce v\u00EAtement est propre : place-le dans l'armoire.");
                else if (cible == NQ_D_PLATEAU) refus = sf::String(L"Le plateau est r\u00E9serv\u00E9 aux verres et aux tasses.");
                else if (d.estPleinePour(o)) refus = sf::String(L"Cet emplacement est d\u00E9j\u00E0 pris.");
                nqMessage(refus, 2, now);
                return;
            }
            nqDests[static_cast<std::size_t>(cible)].recevoir(o, cible);   // la destination range l'objet
            nqTenu = -1;
            o.devenirMissionCourante(nqMissionCourante);
            nqAction(nqMissionCourante, p, o.messageReussite(), now);
        };

    // Mise a jour : frottement (bouton maintenu + deplacement), particules, fin du stage
    auto nqMettreAJour = [&](float now, sf::Vector2f p, bool enfonce)
        {
            nqPointeurPrec = nqPointeur;
            nqPointeur = p;
            nqPointeurM = nqVersMonde(p);
            nqTemps = now;
            nqParts.erase(std::remove_if(nqParts.begin(), nqParts.end(),
                [&](const NqPart& q) { return q.estExpiree(now); }), nqParts.end());
            nqFlots.erase(std::remove_if(nqFlots.begin(), nqFlots.end(),
                [&](const NqFlot& f) { return f.estExpire(now); }), nqFlots.end());
            if (stageTermine) return;
            if (nqToutFini)
            {
                if (now - nqToutFiniT >= 2.2f) stageTermine = true;
                return;
            }
            if (enfonce && nqTenu < 0)
            {
                float dist = std::hypot(nqPointeur.x - nqPointeurPrec.x, nqPointeur.y - nqPointeurPrec.y);
                if (dist > 0.5f)
                {
                    dist = std::min(dist, 40.f);
                    for (NqZone& z : nqZones)
                    {
                        if (z.estNettoyee() || !nqDansPoly(nqPointeurM, nqPolyZone(z))) continue;
                        const float div = 200.f;
                        z.frotter(dist / div);
                        if (nqAlea() < 0.5f)
                            nqEtincelles(nqPointeurM, 1, nqC(255, 244, 190), now);
                        if (z.terminerSiPropre())
                        {
                            sf::String m = L"Poussi\u00E8re enlev\u00E9e du bureau !";
                            z.devenirMissionCourante(nqMissionCourante);
                            nqAction(nqMissionCourante, nqPointeurM, m, now);
                        }
                        break;
                    }
                }
            }
            bool tout = true;
            for (int m = 0; m < NQ_NB_MISSIONS; m++) if (nqEtatMission(m) != 2) tout = false;
            if (tout) { nqToutFini = true; nqToutFiniT = now; nqTempsFin = now; }
        };

    // ========================================================================
    // NQIYA : INTERFACE (HUD, liste des missions, messages) ET ECRAN FINAL
    // ========================================================================
    auto nqTxt = [&](const sf::String& s, unsigned taille, float x, float y, sf::Color c, int align = 0, bool gras = true)
        {
            sf::Text t(font, s, taille);
            if (gras) t.setStyle(sf::Text::Bold);
            t.setFillColor(c);
            const sf::FloatRect b = t.getLocalBounds();
            float ox = b.position.x;
            if (align == 1) ox += b.size.x / 2.f;
            else if (align == 2) ox += b.size.x;
            t.setOrigin({ ox, 0.f });
            t.setPosition({ x, y });
            window.draw(t);
        };
    auto nqCadre = [&](float x, float y, float w, float h, sf::Color fond, sf::Color bord)
        {
            nqRect(x + 3.f, y + 4.f, w, h, nqC(0, 0, 0, 70));
            nqRect(x, y, w, h, fond);
            nqRect(x, y, w, 2.f, bord); nqRect(x, y + h - 2.f, w, 2.f, bord);
            nqRect(x, y, 2.f, h, bord); nqRect(x + w - 2.f, y, 2.f, h, bord);
        };
    auto nqCoche = [&](float cx, float cy, float r, sf::Color col)
        {
            nqLigne({ cx - r * 0.45f, cy }, { cx - r * 0.1f, cy + r * 0.35f }, r * 0.28f, col);
            nqLigne({ cx - r * 0.1f, cy + r * 0.35f }, { cx + r * 0.5f, cy - r * 0.4f }, r * 0.28f, col);
        };

    auto nqDessinerInterface = [&](float now)
        {
            nqCible = &nqMesh;
            nqMesh.clear();
            const std::pair<int, int> act = nqActionsTotal();
            const float fr = act.second > 0 ? static_cast<float>(act.first) / static_cast<float>(act.second) : 0.f;
            const int mAff = nqMissionAffichee();
            const sf::Color OR2 = nqC(255, 215, 90), VERT = nqC(65, 150, 125), FOND = nqC(25, 70, 60, 225);

            // --- HUD (x 124..832, sous le bouton ACCUEIL) ---
            nqCadre(124.f, 8.f, 708.f, 68.f, FOND, nqC(240, 200, 90, 210));
            nqRect(124.f, 8.f, 6.f, 68.f, VERT);
            nqRect(142.f, 62.f, 674.f, 8.f, nqC(0, 0, 0, 110));
            nqQuad4({ 142.f, 62.f }, { 142.f + 674.f * fr, 62.f }, { 142.f + 674.f * fr, 70.f }, { 142.f, 70.f },
                VERT, nqC(240, 200, 90), nqC(240, 200, 90), VERT);

            // --- Liste des 6 missions ---
            const float px = 838.f, py = 92.f, pw = 156.f;
            nqCadre(px, py, pw, 34.f + NQ_NB_MISSIONS * 40.f, FOND, nqC(240, 200, 90, 210));
            for (int m = 0; m < NQ_NB_MISSIONS; m++)
            {
                const float y0 = py + 32.f + m * 40.f;
                const int et = nqEtatMission(m);
                const float flash = std::clamp(1.f - (now - nqMissionFinieT[m]) / 1.2f, 0.f, 1.f);
                if (m == mAff && et != 2) nqRect(px + 4.f, y0, pw - 8.f, 38.f, nqC(255, 255, 255, 26));
                if (flash > 0.f) nqRect(px + 4.f, y0, pw - 8.f, 38.f, nqC(255, 226, 110, static_cast<int>(90 * flash)));
                const sf::Vector2f c(px + 22.f, y0 + 19.f);
                if (et == 2)
                {
                    nqEll(c.x, c.y, 11.f, 11.f, nqC(70, 190, 130));
                    nqCoche(c.x, c.y, 11.f, nqC(255, 255, 255));
                }
                else if (et == 1)
                {
                    nqEll(c.x, c.y, 11.f, 11.f, nqC(240, 180, 60, static_cast<int>(180 + 60 * std::sin(now * 5.f))));
                    nqEll(c.x, c.y, 4.f, 4.f, nqC(255, 255, 255), 10);
                }
                else
                {
                    nqAnneau(c.x, c.y, 8.f, 8.f, 2.5f, nqC(170, 190, 186));
                }
            }

            // --- Message de retour (bas de l'ecran, ne masque pas la chambre) ---
            nqCadre(150.f, 596.f, 700.f, 48.f, nqC(20, 52, 48, 230), nqC(240, 200, 90, 210));
            const float age = now - nqMsgT0;
            sf::Color bandeau = nqC(65, 150, 125);
            if (age < 5.f && nqMsgType == 2) bandeau = nqC(205, 90, 66);
            else if (age < 5.f && nqMsgType == 3) bandeau = nqC(70, 130, 190);
            nqRect(150.f, 596.f, 6.f, 48.f, bandeau);
            // fenetre / etoile d'action : petit rebond a chaque message
            // Bulle d'info sous la main (nom de l'objet survole)
            sf::String bulle;
            if (!nqToutFini && !stageTermine && nqTenu < 0)
            {
                const int h = nqTrouver(nqPointeurM);
                if (h >= 0) bulle = nqObjs[static_cast<std::size_t>(h)].nom();
                else if (!nqFenetreOuverte && nqDansPoly(nqPointeurM, nqPolyFenetre)) bulle = sf::String(L"Ouvrir la fen\u00EAtre");
            }
            float bw = 0.f;
            if (bulle.getSize() > 0)
            {
                sf::Text tt(font, bulle, 13);
                tt.setStyle(sf::Text::Bold);
                bw = tt.getLocalBounds().size.x + 16.f;
                const float bx = std::clamp(nqPointeur.x + 22.f, 4.f, 996.f - bw);
                nqCadre(bx, nqPointeur.y - 40.f, bw, 24.f, nqC(25, 70, 60, 235), nqC(240, 200, 90, 220));
            }
            window.draw(nqMesh);

            // --- Textes du HUD ---
            nqTxt(sf::String(L"Mission Propret\u00E9"), 20, 142.f, 9.f, OR2);
            sf::Text nqNomStage(font, L"Mission Propret\u00E9", 20);     // mesure du nom pour placer la mission juste apres
            nqNomStage.setStyle(sf::Text::Bold);
            const float nqXMission = 142.f + nqNomStage.getLocalBounds().size.x + 30.f;
            nqTxt(sf::String(L"MISSION ") + sf::String(std::to_wstring(mAff + 1)) + sf::String(L" / 6  -  ") + sf::String(NQ_TITRE[mAff]),
                14, nqXMission, 13.f, nqC(255, 255, 255));
            nqTxt(sf::String(L"ACTIONS : ") + sf::String(std::to_wstring(act.first)) + sf::String(L" / ") + sf::String(std::to_wstring(act.second)),
                15, 818.f, 11.f, OR2, 2);
            nqTxt(sf::String(NQ_OBJECTIF[mAff]), 13, 142.f, 38.f, nqC(225, 238, 232), 0, false);
            nqTxt(sf::String(std::to_wstring(static_cast<int>(fr * 100.f + 0.5f))) + sf::String(L" %"), 13, 818.f, 38.f, OR2, 2);

            nqTxt(sf::String(L"MISSIONS"), 13, px + 14.f, py + 7.f, OR2);
            for (int m = 0; m < NQ_NB_MISSIONS; m++)
            {
                const float y0 = py + 32.f + m * 40.f;
                const int et = nqEtatMission(m);
                const std::pair<int, int> c = nqCompte(m);
                nqTxt(sf::String(std::to_wstring(m + 1)) + sf::String(L". ") + sf::String(NQ_COURT[m]), 13, px + 40.f, y0 + 3.f,
                    et == 2 ? nqC(150, 230, 180) : nqC(255, 255, 255));
                nqTxt(sf::String(et == 2 ? L"Termin\u00E9e" : (et == 1 ? L"En cours" : L"Non commenc\u00E9e")), 10, px + 40.f, y0 + 21.f,
                    et == 2 ? nqC(120, 210, 160) : (et == 1 ? nqC(255, 200, 90) : nqC(170, 190, 186)), 0, false);
                nqTxt(sf::String(std::to_wstring(c.first)) + sf::String(L"/") + sf::String(std::to_wstring(c.second)), 13, px + pw - 10.f, y0 + 10.f,
                    OR2, 2);
            }

            // message : reussite / erreur / information, sinon objectif ou aide de depot
            sf::String l1, l2;
            if (age < 5.f) { l1 = nqMsg; l2 = nqMsgSub; }
            else if (nqTenu >= 0)
            {
                const NqObj& o = nqObjs[static_cast<std::size_t>(nqTenu)];
                l1 = sf::String(L"Tu tiens : ") + o.nom();
                l2 = sf::String(L"Clique pour le d\u00E9poser ") + o.ouDeposer() + sf::String(L".");
            }
            else
            {
                l1 = sf::String(L"Objectif : ") + sf::String(NQ_TITRE[mAff]);
                l2 = sf::String(NQ_OBJECTIF[mAff]);
            }
            if (l2.getSize() > 0)
            {
                nqTxt(l1, 15, 500.f, 600.f, nqC(255, 255, 255), 1);
                nqTxt(l2, 12, 500.f, 621.f, nqC(255, 226, 150), 1, false);
            }
            else
                nqTxt(l1, 15, 500.f, 610.f, nqC(255, 255, 255), 1);

            if (bulle.getSize() > 0)
            {
                const float bx = std::clamp(nqPointeur.x + 22.f, 4.f, 996.f - bw);
                nqTxt(bulle, 13, bx + 8.f, nqPointeur.y - 37.f, nqC(255, 255, 255));
            }
            for (const NqFlot& f : nqFlots)
                // MODIF : chaque "+1" calcule sa position
                f.dessiner(now, [&](const sf::String& txt, float x, float y, sf::Color col, float u)
                    { nqTxt(txt, 22, x, y, nqAlpha(col, 255.f * (1.f - u)), 1); });
        };

    auto nqDessinerVictoire = [&](float now, sf::Vector2f souris)
        {
            nqCible = &nqMesh;
            nqMesh.clear();
            nqRect(0.f, 0.f, 1000.f, 650.f, nqC(10, 20, 30, 150));
            const sf::Color confettis[5] = { nqC(255, 215, 90), nqC(65, 150, 125), nqC(240, 120, 90), nqC(90, 170, 230), nqC(255, 255, 255) };
            for (int i = 0; i < 36; i++)
            {
                const float x = std::fmod(i * 97.f + std::sin(now + i) * 20.f, 1000.f);
                const float y = std::fmod(now * (40.f + (i % 4) * 22.f) + i * 53.f, 700.f) - 25.f;
                nqQuad({ x, y - 5.f }, { x + 4.f, y }, { x, y + 5.f }, { x - 4.f, y }, confettis[i % 5]);
            }
            const float X = 140.f, Y = 60.f, W = 720.f, H = 426.f;
            nqCadre(X, Y, W, H, nqC(250, 243, 224, 246), nqC(240, 200, 90));
            nqRect(X + 2.f, Y + 2.f, W - 4.f, 80.f, nqC(25, 70, 60));
            nqRect(X + 2.f, Y + 82.f, W - 4.f, 3.f, nqC(240, 200, 90));
            const sf::Color teal = nqC(52, 126, 132), terre = nqC(196, 100, 70);
            for (int i = 0; i < 18; i++)
            {
                const float cx = X + 20.f + i * 40.f;
                nqQuad({ cx, Y + H - 14.f }, { cx + 8.f, Y + H - 8.f }, { cx, Y + H - 2.f }, { cx - 8.f, Y + H - 8.f }, (i % 2) ? terre : teal);
            }
            for (int m = 0; m < NQ_NB_MISSIONS; m++)
            {
                const float y = 160.f + m * 28.f;
                if (m % 2 == 0) nqRect(X + 30.f, y - 3.f, W - 60.f, 26.f, nqC(235, 224, 196, 140));
                nqEll(X + 56.f, y + 10.f, 10.f, 10.f, nqC(70, 190, 130));
                nqCoche(X + 56.f, y + 10.f, 10.f, nqC(255, 255, 255));
            }
            window.draw(nqMesh);

            nqTxt(sf::String(L"BRAVO ! LA CHAMBRE EST PROPRE !"), 30, 500.f, 72.f, nqC(255, 215, 90), 1);
            nqTxt(sf::String(L"Les 6 missions sont accomplies : une chambre propre, c'est une chambre saine."), 15, 500.f, 114.f, nqC(236, 244, 238), 1, false);
            for (int m = 0; m < NQ_NB_MISSIONS; m++)
            {
                const float y = 160.f + m * 28.f;
                const std::pair<int, int> c = nqCompte(m);
                nqTxt(sf::String(L"Mission ") + sf::String(std::to_wstring(m + 1)) + sf::String(L"  -  ") + sf::String(NQ_RESULTAT[m]),
                    16, X + 78.f, y, nqC(30, 80, 72));
                nqTxt(sf::String(std::to_wstring(c.first)) + sf::String(L" / ") + sf::String(std::to_wstring(c.second)), 15,
                    X + W - 50.f, y + 1.f, nqC(160, 110, 40), 2);
            }
            const std::pair<int, int> act = nqActionsTotal();
            const int sec = static_cast<int>(nqTempsFin);
            nqTxt(sf::String(L"Actions : ") + sf::String(std::to_wstring(act.first)) + sf::String(L" / ") + sf::String(std::to_wstring(act.second))
                + sf::String(L"     Temps : ") + sf::String(std::to_wstring(sec / 60)) + sf::String(L" min ") + sf::String(std::to_wstring(sec % 60)) + sf::String(L" s"),
                17, 500.f, 366.f, nqC(150, 100, 40), 1);
            dessinerBouton(boutonSuivant, sf::Color(65, 150, 125), texteSuivant, souris);
            dessinerBouton(boutonMenuPrincipal, sf::Color(60, 130, 190), texteMenuPrincipal, souris);
        };

    // Stage complet (appele par la boucle principale quand stageChoisi == 1)
    auto nqDessiner = [&](float now, sf::Vector2f souris)
        {
            nqTemps = now;
            nqDessinerScene(now);
            nqDessinerInterface(now);
            if (stageTermine) nqDessinerVictoire(now, souris);
        };

    // L'objet tenu est dessine APRES la main : il apparait dans la paume
    auto nqDessinerObjetTenu = [&]()
        {
            if (nqTenu < 0 || stageTermine) return;
            const NqObj& o = nqObjs[static_cast<std::size_t>(nqTenu)];
            nqCible = &nqMeshTenu;
            nqMeshTenu.clear();
            o.dessinerDansLaMain(nqPointeur + sf::Vector2f(14.f, 46.f), 1.05f * NQ_ZOOM, nqDessinerObjet);
            nqCible = &nqMesh;
            window.draw(nqMeshTenu);
        };

    // ========================================================================
    // BOUTON "ACCUEIL" (commun aux stages) : en haut a gauche, retour au menu START
    // ========================================================================
    sf::RectangleShape boutonRetour({ 104.f, 30.f });
    boutonRetour.setPosition({ 10.f, 8.f });

    sf::Text texteRetour(font, "< ACCUEIL", 14);
    texteRetour.setStyle(sf::Text::Bold);
    texteRetour.setFillColor(sf::Color::White);
    centrerTexte(texteRetour, { 62.f, 22.f });

    // ========================================================================
    // ECRAN FINAL DE SENSIBILISATION (apres la victoire du dernier stage : DAW)
    // ========================================================================
    std::vector<sf::Text> textesFinal;
    auto ligneFinal = [&](const wchar_t* texte, unsigned taille, float y, sf::Color couleur, bool gras)
        {
            sf::Text t(font, texte, taille);
            if (gras) t.setStyle(sf::Text::Bold);
            t.setFillColor(couleur);
            const float largeur = t.getLocalBounds().size.x;
            if (largeur > 740.f)                // le texte tient toujours dans la carte
                t.setScale({ 740.f / largeur, 740.f / largeur });
            centrerTexte(t, { 500.f, y });
            textesFinal.push_back(t);
        };

    const sf::Color finalVert(35, 115, 95), finalEncre(40, 35, 70), finalViolet(66, 22, 118);

    // Titre et felicitations
    ligneFinal(L"KHTWA : Chaque petit geste compte !", 36, 86.f, finalViolet, true);
    ligneFinal(L"Bravo ! Tu as termin\u00E9 toutes les missions de KHTWA.", 23, 142.f, finalVert, true);

    // Paragraphe 1
    ligneFinal(L"Tu as appris que garder son environnement propre, \u00E9conomiser l'eau,", 20, 194.f, finalEncre, false);
    ligneFinal(L"respecter les r\u00E8gles de la route et prot\u00E9ger l'\u00E9nergie", 20, 222.f, finalEncre, false);
    ligneFinal(L"sont des gestes importants.", 20, 250.f, finalEncre, false);

    // Paragraphe 2
    ligneFinal(L"Mais le plus important, c'est de continuer \u00E0 appliquer ces bonnes habitudes", 20, 298.f, finalEncre, false);
    ligneFinal(L"dans ta vie quotidienne, \u00E0 l'\u00E9cole, \u00E0 la maison et partout autour de toi.", 20, 326.f, finalEncre, false);

    // Les deux phrases importantes (en gras)
    ligneFinal(L"Un petit geste aujourd'hui peut construire un meilleur monde demain !", 22, 396.f, finalViolet, true);
    ligneFinal(L"Sois responsable, prot\u00E8ge ton environnement et inspire les autres !", 22, 448.f, finalVert, true);

    sf::RectangleShape boutonFinal({ 340.f, 56.f });
    boutonFinal.setPosition({ 330.f, 510.f });
    boutonFinal.setFillColor(sf::Color(65, 150, 125));

    sf::Text texteFinal(font, L"Retour \u00E0 l'accueil", 26);
    texteFinal.setFillColor(sf::Color::White);
    centrerTexte(texteFinal, { 500.f, 538.f });

    auto dessinerEcranFinal = [&](sf::Vector2f souris)
        {
            qR(0.f, 0.f, 1000.f, 650.f, sf::Color(10, 8, 36, 150));          // voile sur le decor
            qR(98.f, 48.f, 820.f, 560.f, sf::Color(0, 0, 0, 90));            // ombre
            qR(90.f, 40.f, 820.f, 560.f, sf::Color(255, 250, 238));          // carte
            qR(90.f, 40.f, 820.f, 10.f, sf::Color(65, 150, 125));            // 4 couleurs des stages
            qR(295.f, 40.f, 205.f, 10.f, sf::Color(60, 130, 190));
            qR(500.f, 40.f, 205.f, 10.f, sf::Color(220, 145, 65));
            qR(705.f, 40.f, 205.f, 10.f, sf::Color(145, 105, 180));
            qR(330.f, 114.f, 340.f, 3.f, sf::Color(240, 200, 90));           // filet dore
            qR(115.f, 366.f, 770.f, 112.f, sf::Color(255, 232, 160, 150));   // encadre important
            qR(115.f, 366.f, 8.f, 112.f, sf::Color(240, 180, 60));

            for (const sf::Text& t : textesFinal)
                window.draw(t);

            dessinerBouton(boutonFinal, sf::Color(65, 150, 125), texteFinal, souris);
        };

    auto dessinerRetour = [&](sf::Vector2f souris)
        {
            const bool survol = boutonRetour.getGlobalBounds().contains(souris);
            qR(14.f, 12.f, 104.f, 30.f, sf::Color(0, 0, 0, 90));
            qR(10.f, 8.f, 104.f, 30.f, survol ? sf::Color(236, 104, 62) : sf::Color(196, 64, 48));
            qR(10.f, 8.f, 104.f, 12.f, sf::Color(255, 255, 255, 40));
            qR(10.f, 8.f, 104.f, 2.f, sf::Color(240, 200, 90));
            qR(10.f, 36.f, 104.f, 2.f, sf::Color(240, 200, 90));
            qR(10.f, 8.f, 2.f, 30.f, sf::Color(240, 200, 90));
            qR(112.f, 8.f, 2.f, 30.f, sf::Color(240, 200, 90));
            window.draw(texteRetour);
        };

    // ========================================================================
    // 9. BOUCLE PRINCIPALE DU JEU (tourne tant que la fenetre est ouverte)
    // ========================================================================
    while (window.isOpen())
    {
        // --------------------------------------------------------------------
        // A) GESTION DES EVENEMENTS (fermeture, clics)
        // --------------------------------------------------------------------
        while (const std::optional<sf::Event> event = window.pollEvent())
        {
            // Clic sur la croix : on ferme la fenetre
            if (event->is<sf::Event::Closed>())
            {
                window.close();
            }

            // DAW : clavier (Echap = fermer le panneau, 1/2/3 = choisir une action, Entree = rejouer)
            if (const auto* touche = event->getIf<sf::Event::KeyPressed>())
            {
                if (stageChoisi == 4 && dawActif)
                    dawTouche(touche->code);
            }

            // Clic de souris
            if (event->is<sf::Event::MouseButtonPressed>())
            {
                // On ne garde que le clic GAUCHE
                if (event->getIf<sf::Event::MouseButtonPressed>()->button
                    == sf::Mouse::Button::Left)
                {
                    // Position de la souris dans la fenetre
                    sf::Vector2i position = sf::Mouse::getPosition(window);

                    sf::Vector2f positionSouris(
                        static_cast<float>(position.x),
                        static_cast<float>(position.y)
                    );

                    // BOUTON ACCUEIL (dans tous les stages) : retour au menu START
                    const bool clicRetour = !menuActif && !menuActifn9iya
                        && boutonRetour.getGlobalBounds().contains(positionSouris);

                    if (clicRetour)
                    {
                        stageChoisi = 0;
                        menuActif = true;
                        menuActifn9iya = true;
                        std::cout << "Retour a l'accueil" << std::endl;
                    }
                    else if (ecranFinal)
                    {
                        // ECRAN FINAL : seul le bouton "Retour a l'accueil" repond
                        if (boutonFinal.getGlobalBounds().contains(positionSouris))
                        {
                            ecranFinal = false;      // menuActif est deja true : menu START
                            std::cout << "Retour a l'accueil" << std::endl;
                        }
                    }
                    else if (menuActif)
                    {
                        // MENU START : clic sur START -> on passe au menu des stages
                        sf::FloatRect limitesBouton = bouton.getGlobalBounds();

                        if (limitesBouton.contains(positionSouris))
                        {
                            std::cout << "Bienvenue dans KHTWA !" << std::endl;

                            if (!musiqueDemarree)
                            {
                                if (musiqueFond.openFromFile("assets/sounds/music/background.mp3"))
                                {
                                    musiqueFond.setLooping(true);
                                    musiqueFond.play();
                                    musiqueDemarree = true;
                                    std::cout << "Musique lancee !" << std::endl;
                                }
                                else
                                {
                                    std::cout << "Erreur : impossible de charger la musique !" << std::endl;
                                }
                            }

                            menuActif = false;
                        }
                    }
                    else if (menuActifn9iya)
                    {
                        if (boutonNqiya.getGlobalBounds().contains(positionSouris))
                        {
                            stageChoisi = 1;
                            reinitialiserNqiya();
                            std::cout << "Stage NQIYA choisi !" << std::endl;
                            menuActifn9iya = false;
                        }
                        else if (boutonQatra.getGlobalBounds().contains(positionSouris))
                        {
                            stageChoisi = 2;
                            reinitialiserQatra();   // QATRA repart de zero a chaque entree
                            std::cout << "Stage QATRA choisi !" << std::endl;
                            menuActifn9iya = false;
                        }
                        else if (boutonTri9.getGlobalBounds().contains(positionSouris))
                        {
                            stageChoisi = 3;
                            std::cout << "Stage TRI9 SALAMA choisi !" << std::endl;
                            menuActifn9iya = false;
                        }
                        else if (boutonDaw.getGlobalBounds().contains(positionSouris))
                        {
                            stageChoisi = 4;
                            std::cout << "Stage DAW choisi !" << std::endl;
                            menuActifn9iya = false;
                        }

                        std::cout << "Stage selectionne : "
                            << stageChoisi << std::endl;
                    }

                    else if (stageChoisi == 1 && !stageTermine)
                    {
                        // STAGE NQIYA : 5 activites (ramassage, tri, banc, arbres, camion-poubelle).
                        // (bloque automatiquement une fois le stage termine)
                        sf::Vector2f pointeur =
                            window.mapPixelToCoords(position, window.getDefaultView());

                        nqClic(pointeur);
                    }
                    else if (stageChoisi == 1 && stageTermine)
                    {
                        // ECRAN DE VICTOIRE : seuls les 2 boutons repondent aux clics.
                        sf::Vector2f pointeur =
                            window.mapPixelToCoords(position, window.getDefaultView());

                        if (boutonSuivant.getGlobalBounds().contains(pointeur))
                        {
                            // STAGE SUIVANT : direct vers QATRA, sans repasser par le menu
                            stageChoisi = 2;
                            reinitialiserQatra();
                            std::cout << "Stage QATRA choisi !" << std::endl;
                        }
                        else if (boutonMenuPrincipal.getGlobalBounds().contains(pointeur))
                        {
                            // MENU PRINCIPAL : retour au menu START
                            stageChoisi = 0;
                            menuActif = true;
                            menuActifn9iya = true;
                            std::cout << "Retour au menu principal" << std::endl;
                        }
                    }
                    else if (stageChoisi == 2 && qatraTermine)
                    {
                        // ECRAN DE VICTOIRE DE QATRA (bleu) : seuls les 2 boutons repondent.
                        // (pendant la petite animation de reussite, rien ne se passe)
                        if (qatraPanneauVisible())
                        {
                            sf::Vector2f pointeur =
                                window.mapPixelToCoords(position, window.getDefaultView());

                            if (boutonSuivant.getGlobalBounds().contains(pointeur))
                            {
                                // STAGE SUIVANT : direct vers TRI9 SALAMA
                                stageChoisi = 3;
                                std::cout << "Stage TRI9 SALAMA choisi !" << std::endl;
                            }
                            else if (boutonMenuPrincipal.getGlobalBounds().contains(pointeur))
                            {
                                // MENU PRINCIPAL : retour au menu START
                                stageChoisi = 0;
                                menuActif = true;
                                menuActifn9iya = true;
                                std::cout << "Retour au menu principal" << std::endl;
                            }
                        }
                    }
                    else if (stageChoisi == 2)
                    {
                        // STAGE QATRA : clics sur les scenes.

                        // ---- SCENE 1 : SALLE DE BAIN (clic sur le mitigeur) ----
                        // On ne regarde cette scene que si elle n'est pas deja corrigee :
                        // ainsi un 2e clic ne peut JAMAIS compter une 2e fois.
                        if (!sdbCorrigee)
                        {
                            // Pixel de la fenetre -> coordonnees DE LA SCENE (via sa vue)
                            sf::Vector2f pointeurSdb =
                                window.mapPixelToCoords(position, vueClicSdb);

                            if (sdbHitbox.contains(pointeurSdb))
                            {
                                sdbCorrigee = true;                                  // scene terminee
                                sdbTempsArret = chronoStage.getElapsedTime().asSeconds();   // pour l'effet
                                situationsCorrigees++;                               // +1 exactement
                                std::cout << "QATRA : douche eteinte ("
                                    << situationsCorrigees << "/" << totalSituations << ")" << std::endl;
                            }
                            // Clic ailleurs : on ne fait rien (score inchange).
                        }

                        // ---- SCENE 2 : CUISINE (clic sur le robinet qui fuit) ----
                        if (!cuisineCorrigee)
                        {
                            sf::Vector2f pointeurCuisine =
                                window.mapPixelToCoords(position, vueClicCuisine);

                            if (cuisineHitbox.contains(pointeurCuisine))
                            {
                                cuisineCorrigee = true;                              // scene terminee
                                cuisineTempsArret = chronoStage.getElapsedTime().asSeconds();
                                situationsCorrigees++;                               // +1 exactement
                                std::cout << "QATRA : robinet repare ("
                                    << situationsCorrigees << "/" << totalSituations << ")" << std::endl;
                            }
                        }

                        // ---- SCENE 3 : JARDIN (saisir le bec du tuyau) ----
                        // Ici on ne fait que SAISIR le bec. Le deplacement et la reussite
                        // sont geres a chaque image dans l'etape B plus bas.
                        if (!jardinCorrigee && !jardinTient)
                        {
                            sf::Vector2f pointeurJardin =
                                window.mapPixelToCoords(position, vueClicJardin);

                            // Zone de saisie = autour du bec (elle suit le bec quand il bouge)
                            sf::Vector2f dirBec = jardinDir();
                            sf::Vector2f centreBec = jardinBec - dirBec * 9.f;
                            sf::FloatRect hitboxBec(
                                { centreBec.x - 26.f, centreBec.y - 20.f }, { 52.f, 40.f });

                            if (hitboxBec.contains(pointeurJardin))
                            {
                                jardinTient = true;
                                jardinDecalage = jardinBec - pointeurJardin;   // le bec ne "saute" pas
                            }
                        }

                        // ---- SCENE 4 : GARAGE (1. arreter le tuyau, 2. utiliser le seau) ----
                        if (!garageCorrigee)
                        {
                            sf::Vector2f pointeurGarage =
                                window.mapPixelToCoords(position, vueClicGarage);

                            if (!garageTuyauArrete)
                            {
                                // ETAPE 1 : clic sur le robinet / le tuyau / la lance
                                for (const sf::FloatRect& zone : garageHitboxTuyau)
                                {
                                    if (zone.contains(pointeurGarage))
                                    {
                                        garageTuyauArrete = true;
                                        garageTempsTuyau = chronoStage.getElapsedTime().asSeconds();
                                        std::cout << "QATRA : tuyau du garage arrete" << std::endl;
                                        break;
                                    }
                                }
                            }
                            else if (garageHitboxSeau.contains(pointeurGarage))
                            {
                                // ETAPE 2 : le tuyau est arrete ET on clique sur le seau
                                garageCorrigee = true;                               // scene terminee
                                garageTempsSeau = chronoStage.getElapsedTime().asSeconds();
                                situationsCorrigees++;                               // +1 exactement
                                std::cout << "QATRA : seau utilise ("
                                    << situationsCorrigees << "/" << totalSituations << ")" << std::endl;
                            }
                        }
                    }
                    else if (stageChoisi == 3 && t9Actif && t9Termine)
                    {
                        // ECRAN DE VICTOIRE DE TRI9 SALAMA : seuls les 2 boutons repondent aux clics
                        // (le panneau apparait un peu apres la derniere correction)
                        if (t9PanneauVisible())
                        {
                            sf::Vector2f pointeur =
                                window.mapPixelToCoords(position, window.getDefaultView());

                            if (boutonSuivant.getGlobalBounds().contains(pointeur))
                            {
                                // STAGE SUIVANT : direct vers DAW, sans repasser par le menu
                                stageChoisi = 4;
                                std::cout << "Stage DAW choisi !" << std::endl;
                            }
                            else if (boutonMenuPrincipal.getGlobalBounds().contains(pointeur))
                            {
                                // MENU PRINCIPAL : retour au menu START
                                stageChoisi = 0;
                                menuActif = true;
                                menuActifn9iya = true;
                                std::cout << "Retour au menu principal" << std::endl;
                            }
                        }
                    }
                    else if (stageChoisi == 3 && t9Actif)
                    {
                        // STAGE TRI9 SALAMA : 1) clic sur un equipement, 2) clic sur le danger.
                        // (le bouton ACCUEIL est deja traite tout en haut : il n'arrive jamais ici)
                        sf::Vector2f pointeur =
                            window.mapPixelToCoords(position, window.getDefaultView());

                        int equipClique = -1;
                        for (int i = 0; i < 5; i++)
                        {
                            if (t9ZoneEquip(i).contains(pointeur))
                            {
                                equipClique = i;
                                break;
                            }
                        }

                        if (equipClique >= 0)
                        {
                            // Clic dans la barre d'equipements : on memorise l'equipement
                            if (t9Corrige[equipClique])
                                t9Annoncer("CET EQUIPEMENT EST DEJA UTILISE !", 2);
                            else
                                t9EquipChoisi = equipClique;
                        }
                        else
                        {
                            // Clic ailleurs : est-ce sur un des 5 dangers ?
                            for (int i = 0; i < 5; i++)
                            {
                                if (t9SurDanger(i, pointeur))
                                {
                                    t9ClicDanger(i);
                                    break;
                                }
                            }
                            // Clic dans le vide : on ne fait rien.
                        }
                    }
                    else if (stageChoisi == 4 && dawActif)
                    {
                        // STAGE DAW : objets du salon, panneau d'actions, ecran de victoire
                        // (le bouton ACCUEIL est deja traite tout en haut : il n'arrive jamais ici)
                        const sf::Vector2f pointeurDaw =
                            window.mapPixelToCoords(position, window.getDefaultView());
                        dawClic(pointeurDaw);
                    }
                }
            }
        }

        // --------------------------------------------------------------------
        // B) MISE A JOUR DE LA POSITION DE LA MAIN
        // --------------------------------------------------------------------

                // Curseur Windows : visible dans les menus, cache dans un stage.
        // (on ne change l'etat que lorsqu'il doit changer)
        const bool enStage = !menuActif && !menuActifn9iya;
        if (curseurWindowsVisible == enStage)
        {
            curseurWindowsVisible = !enStage;
            window.setMouseCursorVisible(curseurWindowsVisible);
        }

        // TRI9 SALAMA : remise a zero a CHAQUE entree dans le stage (menu, stage suivant, accueil puis retour)
        if (stageChoisi == 3 && !t9Actif)
        {
            reinitialiserTri9();
            t9Actif = true;
        }
        else if (stageChoisi != 3)
        {
            t9Actif = false;
        }

        // DAW : remise a zero a CHAQUE entree dans le stage (menu, stage suivant, accueil puis retour)
        if (stageChoisi == 4 && !dawActif)
        {
            reinitialiserDaw();
            dawActif = true;
        }
        else if (stageChoisi != 4)
        {
            dawActif = false;
        }

        sf::Vector2i positionPixel = sf::Mouse::getPosition(window);

        sf::Vector2f positionSouris =
            window.mapPixelToCoords(positionPixel, window.getDefaultView());

        // La main (et le dechet tenu) ne sortent jamais de la fenetre
        positionSouris.x = std::clamp(positionSouris.x, 0.f, 1000.f);
        positionSouris.y = std::clamp(positionSouris.y, 0.f, 650.f);

        joueur.definirClic(sf::Mouse::isButtonPressed(sf::Mouse::Button::Left));
        joueur.deplacer(positionSouris);

        // NQIYA : frottement avec la main (bouton maintenu), animations et fin du stage
        if (stageChoisi == 1 && enStage)
            nqMettreAJour(chronoStage.getElapsedTime().asSeconds(), positionSouris,
                sf::Mouse::isButtonPressed(sf::Mouse::Button::Left));

        // ---- QATRA, JARDIN : glisser le bec du tuyau + verifier si les fleurs sont arrosees ----
        if (stageChoisi == 2 && enStage)
        {
            const float tQ = chronoStage.getElapsedTime().asSeconds();

            if (jardinTient)
            {
                if (!sf::Mouse::isButtonPressed(sf::Mouse::Button::Left))
                {
                    jardinTient = false;     // bouton relache : on lache le tuyau (il reste la ou il est)
                }
                else
                {
                    // le bec suit la souris, convertie dans les coordonnees du jardin
                    sf::Vector2f pointeurJardin =
                        window.mapPixelToCoords(positionPixel, vueClicJardin);
                    jardinBec = pointeurJardin + jardinDecalage;
                    // le bec reste dans la scene
                    jardinBec.x = std::clamp(jardinBec.x, 14.f, 486.f);
                    jardinBec.y = std::clamp(jardinBec.y, 34.f, 270.f);
                }
            }

            if (!jardinCorrigee)
            {
                // Ou retombe le jet ? (meme calcul que dans le dessin du jardin)
                sf::Vector2f vitesseJet = jardinVitesse();
                sf::Vector2f impact = jardinBec + vitesseJet + sf::Vector2f(0.f, 62.f);

                if (jardinFleurs.contains(impact))
                {
                    // le jet est sur les fleurs : on note depuis quand
                    if (jardinDebutZone < 0.f)
                        jardinDebutZone = tQ;

                    // reste dessus pendant 0,8 s -> fleurs arrosees : scene terminee
                    if (tQ - jardinDebutZone >= 0.8f)
                    {
                        jardinCorrigee = true;
                        jardinTempsArret = tQ;
                        jardinTient = false;             // le tuyau se fige sur les fleurs
                        situationsCorrigees++;           // +1 exactement
                        std::cout << "QATRA : fleurs arrosees ("
                            << situationsCorrigees << "/" << totalSituations << ")" << std::endl;
                    }
                }
                else
                {
                    jardinDebutZone = -1.f;              // le jet a quitte les fleurs : on repart de zero
                }
            }
        }

        // ---- QATRA : les 4 situations sont corrigees -> on prepare l'ecran de victoire ----
        // (le panneau lui-meme apparait 1,6 s plus tard, voir qatraPanneauVisible)
        if (stageChoisi == 2 && enStage && !qatraTermine
            && situationsCorrigees >= totalSituations)
        {
            qatraTermine = true;
            qatraTempsFin = chronoStage.getElapsedTime().asSeconds();

            int secondes = static_cast<int>(qatraTempsFin);

            qVictoireResultat.setString(
                "RESULTAT : " + std::to_string(situationsCorrigees) + " / "
                + std::to_string(totalSituations) + " SITUATIONS CORRIGEES");
            qVictoireTemps.setString(
                "TEMPS : " + std::to_string(secondes / 60) + " MIN "
                + std::to_string(secondes % 60) + " S");

            centrerTexte(qVictoireResultat, { 505.f, 335.f });
            centrerTexte(qVictoireTemps, { 505.f, 375.f });
        }

        // --------------------------------------------------------------------
        // C) AFFICHAGE : on efface l'ecran, on dessine, on affiche
        // --------------------------------------------------------------------

        // Efface l'ecran avec une couleur de fond
        window.clear(sf::Color(35, 45, 60));

        // Position actuelle de la souris (sert pour le survol des boutons)
        sf::Vector2f souris = sf::Vector2f(sf::Mouse::getPosition(window));

        // Temps des animations (menus et NQIYA)
        const float tM = horlogeMenu.getElapsedTime().asSeconds();
        const float tN = chronoStage.getElapsedTime().asSeconds();

        // Fond du menu : degrade + orbes + etoiles + confettis + VILLE MODERNE + cadre neon
        if (menuActif || menuActifn9iya)
        {
            window.draw(fondMenu);
            window.draw(orbe1);
            window.draw(orbe2);

            // Etoiles qui scintillent
            for (int i = 0; i < 40; i++)
            {
                float a = 95.f + 85.f * std::sin(tM * 1.5f + i * 0.9f);
                etoile[i].setFillColor(sf::Color(255, 255, 255, alpha(a)));
                window.draw(etoile[i]);
            }

            // Confettis neon (derriere la ville)
            dessinerConfettis(tM);

            // Ville moderne (immeubles + avenue en perspective)
            dessinerVilleMenu(tM);

            // Cadre neon + coins HUD par-dessus
            dessinerCadreNeon(tM);
        }

        if (ecranFinal)
        {
            dessinerEcranFinal(souris);
        }
        else if (menuActif)
        {
            // ---- MENU START : titre KHTWA + bouton START + triangle ----
            float bob = 3.f * std::sin(tM * 2.f);
            titreMenuOmbre.setPosition({ 506.f, 126.f + bob });
            titreMenu.setPosition({ 500.f, 120.f + bob });

            // Effet glitch : les copies cyan / rose oscillent de chaque cote
            float gl = 4.f + 2.f * std::sin(tM * 5.f);
            titreCyan.setPosition({ 500.f - gl, 120.f + bob });
            titreRose.setPosition({ 500.f + gl, 120.f + bob });

            // Lueur doree derriere le titre
            qC(500.f, 122.f, 170.f, sf::Color(255, 210, 90, alpha(20.f + 8.f * std::sin(tM * 2.f))), 1.f, 0.45f);
            qC(500.f, 122.f, 100.f, sf::Color(255, 210, 90, 22), 1.f, 0.5f);

            window.draw(titreMenuOmbre);
            window.draw(titreCyan);
            window.draw(titreRose);
            window.draw(titreMenu);
            window.draw(sousTitreMenu);

            // Filets dores + losanges de chaque cote du sous-titre
            qR(200.f, 184.f, 95.f, 2.f, sf::Color(240, 200, 90, 130));
            qR(705.f, 184.f, 95.f, 2.f, sf::Color(240, 200, 90, 130));
            qC(298.f, 185.f, 4.f, sf::Color(255, 215, 90), 1.f, 1.f, 4);
            qC(702.f, 185.f, 4.f, sf::Color(255, 215, 90), 1.f, 1.f, 4);

            dessinerBouton(bouton, sf::Color(65, 150, 125), nomDuTexte, souris);

            // Le triangle "play" pulse doucement
            float ps = 1.f + 0.08f * std::sin(tM * 4.f);
            triangleStart.setScale({ ps, ps });
            window.draw(triangleStart);

            // Texte qui clignote sous le bouton
            textePress.setFillColor(sf::Color(0, 229, 255,
                alpha(120.f + 135.f * (0.5f + 0.5f * std::sin(tM * 4.f)))));
            window.draw(textePress);
        }
        else if (menuActifn9iya)
        {
            // ---- MENU DES STAGES : titre + 4 boutons ----
            float bob2 = 2.f * std::sin(tM * 2.f);
            float gl2 = 3.f + 1.5f * std::sin(tM * 5.f);
            titreStagesCyan.setPosition({ 500.f - gl2, 110.f + bob2 });
            titreStagesRose.setPosition({ 500.f + gl2, 110.f + bob2 });
            titreStages.setPosition({ 500.f, 110.f + bob2 });
            window.draw(titreStagesCyan);
            window.draw(titreStagesRose);
            window.draw(titreStages);

            // Filet dore + losanges sous le titre
            qR(330.f, 148.f, 340.f, 3.f, sf::Color(240, 200, 90, 170));
            qC(330.f, 149.f, 5.f, sf::Color(255, 215, 90), 1.f, 1.f, 4);
            qC(670.f, 149.f, 5.f, sf::Color(255, 215, 90), 1.f, 1.f, 4);
            qC(500.f, 149.f, 6.f, sf::Color(255, 215, 90), 1.f, 1.f, 4);

            dessinerBouton(boutonNqiya, sf::Color(65, 150, 125), texteNqiya, souris);
            dessinerBouton(boutonQatra, sf::Color(60, 130, 190), texteQatra, souris);
            dessinerBouton(boutonTri9, sf::Color(220, 145, 65), texteTri9, souris);
            dessinerBouton(boutonDaw, sf::Color(145, 105, 180), texteDaw, souris);

            // Etiquettes de niveau posees au-dessus des boutons
            dessinerTagNiveau(214.f, 196.f, 1, sf::Color(120, 255, 110));
            dessinerTagNiveau(564.f, 196.f, 2, sf::Color(0, 229, 255));
            dessinerTagNiveau(214.f, 356.f, 3, sf::Color(255, 214, 10));
            dessinerTagNiveau(564.f, 356.f, 4, sf::Color(255, 64, 160));
        }
        else
        {
            // ---- UN STAGE EST EN COURS ----
            if (stageChoisi == 1)
            {
                // ======== STAGE 1 : NQIYA (chambre a coucher isometrique 2.5D) ========
                nqDessiner(tN, souris);
            }
            else if (stageChoisi == 2)
            {
                // ======== STAGE 2 : QATRA (decor visuel, sans gameplay) ========
                // Temps d'animation de l'eau (chrono deja existant, aucun nouveau timer)
                const float tAnim = chronoStage.getElapsedTime().asSeconds();

                // Les 4 scenes : une vue 500x283 par quart d'ecran (sous le HUD, y >= 84)
                sf::View vueScene(sf::FloatRect({ 0.f, 0.f }, { 500.f, 283.f }));

                vueScene.setViewport(sf::FloatRect({ 0.f, 84.f / 650.f }, { 0.5f, 283.f / 650.f }));
                window.setView(vueScene);
                dessinerSalleDeBain(tAnim);                       // haut gauche

                vueScene.setViewport(sf::FloatRect({ 0.5f, 84.f / 650.f }, { 0.5f, 283.f / 650.f }));
                window.setView(vueScene);
                dessinerCuisine(tAnim);                           // haut droite

                vueScene.setViewport(sf::FloatRect({ 0.f, 367.f / 650.f }, { 0.5f, 283.f / 650.f }));
                window.setView(vueScene);
                dessinerJardin(tAnim);                            // bas gauche

                vueScene.setViewport(sf::FloatRect({ 0.5f, 367.f / 650.f }, { 0.5f, 283.f / 650.f }));
                window.setView(vueScene);
                dessinerGarage(tAnim);                            // bas droite

                // Retour a la vue normale pour les separateurs et le HUD
                window.setView(window.getDefaultView());

                window.draw(qSepV);
                window.draw(qSepVor);
                window.draw(qSepH);
                window.draw(qSepHor);

                // HUD : textes mis a jour (score aligne a droite)
                qHudScore.setString(L"SITUATIONS CORRIG\u00C9ES : "
                    + std::to_wstring(situationsCorrigees) + L" / "
                    + std::to_wstring(totalSituations));
                sf::FloatRect bs = qHudScore.getLocalBounds();
                qHudScore.setOrigin({ bs.position.x + bs.size.x, 0.f });
                qHudScore.setPosition({ 860.f, 11.f });

                float ratioQ = static_cast<float>(situationsCorrigees)
                    / static_cast<float>(totalSituations);
                qHudPourcent.setString(std::to_string(static_cast<int>(ratioQ * 100.f)) + " %");
                sf::FloatRect bp = qHudPourcent.getLocalBounds();
                qHudPourcent.setOrigin({ bp.position.x + bp.size.x, 0.f });
                qHudPourcent.setPosition({ 860.f, 37.f });

                qHudProgress.setSize({ 716.f * ratioQ, 8.f });

                window.draw(qBandeau);
                window.draw(qBandeauLisere);
                window.draw(qHudOmbre);
                window.draw(qHudFond);
                window.draw(qHudBarre);
                window.draw(qHudTitre);
                window.draw(qHudObjectif);
                window.draw(qHudScore);
                window.draw(qHudPourcent);
                window.draw(qHudProgressFond);
                window.draw(qHudProgress);

                // Message de victoire BLEU (par-dessus les scenes, comme NQIYA)
                if (qatraPanneauVisible())
                {
                    window.draw(qVictoireOmbre);
                    window.draw(qVictoireFond);
                    window.draw(qVictoireBarre);
                    window.draw(qVictoireTitre);
                    window.draw(qVictoireResultat);
                    window.draw(qVictoireTemps);
                    dessinerBouton(boutonSuivant, sf::Color(60, 130, 190), texteSuivant, souris);
                    dessinerBouton(boutonMenuPrincipal, sf::Color(45, 85, 175), texteMenuPrincipal, souris);
                }
            }
            else if (stageChoisi == 3)
            {
                // Scene + gameplay : HUD mis a jour a chaque image, puis dessin de la scene
                t9MettreAJourHud(tM);
                dessinerTri9(tM);

                // Message de victoire (par-dessus la scene, qui reste visible autour)
                if (t9PanneauVisible())
                {
                    window.draw(t9VictoireOmbre);
                    window.draw(t9VictoireFond);
                    window.draw(t9VictoireBarre);
                    window.draw(t9VictoireTitre);
                    window.draw(t9VictoireScore);
                    window.draw(t9VictoireTemps);
                    dessinerBouton(boutonSuivant, sf::Color(220, 145, 65), texteSuivant, souris);
                    dessinerBouton(boutonMenuPrincipal, sf::Color(60, 130, 190), texteMenuPrincipal, souris);
                }
            }
            else if (stageChoisi == 4)
            {
                // Stage 4 : DAW (salon + interface), puis ecran de victoire par-dessus
                dessinerDaw(tM);

                if (dawPanneauVisible())
                {
                    qR(0.f, 0.f, 1000.f, 650.f, sf::Color(10, 16, 36, 120));
                    window.draw(dawVictoireOmbre);
                    window.draw(dawVictoireFond);
                    window.draw(dawVictoireBarre);
                    window.draw(dawVictoireTitre);
                    window.draw(dawVictoireSousTitre);
                    window.draw(dawVictoireScore);
                    window.draw(dawVictoireTemps);
                    dessinerBouton(dawBoutonRejouer, sf::Color(220, 145, 65), dawTexteRejouer, souris);
                    dessinerBouton(dawBoutonAccueil, sf::Color(60, 130, 190), dawTexteAccueil, souris);
                }
            }

            // Bouton ACCUEIL (tous les stages)
            dessinerRetour(souris);

            // Main du joueur : au premier plan, uniquement pendant un stage
            joueur.dessiner(window);

            // Objet tenu (NQIYA) : dessine par-dessus la main pour rester visible dans la paume
            if (stageChoisi == 1)
                nqDessinerObjetTenu();
        }
        // Affiche a l'ecran tout ce qui vient d'etre dessine


        window.display();
    }
}