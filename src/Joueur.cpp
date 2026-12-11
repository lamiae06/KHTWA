#include "Joueur.h"
#include <algorithm>
#include <cstdint>

namespace
{
    const sf::Color PEAU(255, 210, 170);      // meme couleur que l'ancienne main
    const sf::Color CONTOUR(120, 75, 55);     // meme contour que l'ancienne main
    const sf::Color MANCHETTE(65, 150, 125);  // vert des boutons KHTWA
    const float EPAISSEUR = 2.2f;             // epaisseur du contour sombre
}

Joueur::Joueur()
{
    // Rectangle : un rectangle sombre un peu plus grand (contour)
    // + le rectangle de couleur par-dessus (remplissage).
    auto rect = [&](float x, float y, float w, float h, sf::Color c)
        {
            auto bord = std::make_unique<sf::RectangleShape>(
                sf::Vector2f(w + 2.f * EPAISSEUR, h + 2.f * EPAISSEUR));
            bord->setPosition({ x - EPAISSEUR, y - EPAISSEUR });
            bord->setFillColor(CONTOUR);
            contour.push_back(std::move(bord));

            auto fond = std::make_unique<sf::RectangleShape>(sf::Vector2f(w, h));
            fond->setPosition({ x, y });
            fond->setFillColor(c);
            remplissage.push_back(std::move(fond));
        };

    // Ellipse (centre cx,cy ; rayons rx,ry ; rotation en degres)
    auto ellipse = [&](float cx, float cy, float rx, float ry, sf::Color c, float rot = 0.f)
        {
            auto faire = [&](float rX, float rY, sf::Color couleur)
                {
                    auto s = std::make_unique<sf::CircleShape>(rX, 36);
                    s->setOrigin({ rX, rX });
                    s->setScale({ 1.f, rY / rX });
                    s->setPosition({ cx, cy });
                    s->setRotation(sf::degrees(rot));
                    s->setFillColor(couleur);
                    return s;
                };
            contour.push_back(faire(rx + EPAISSEUR, ry + EPAISSEUR, CONTOUR));
            remplissage.push_back(faire(rx, ry, c));
        };

    // Petit trait dessine par-dessus (sans contour)
    auto detail = [&](float x, float y, float w, float h, sf::Color c)
        {
            auto s = std::make_unique<sf::RectangleShape>(sf::Vector2f(w, h));
            s->setPosition({ x, y });
            s->setFillColor(c);
            details.push_back(std::move(s));
        };

    // ---- Ordre de creation = ordre de dessin (arriere -> avant) ----
    rect(-3.f, 50.f, 24.f, 13.f, MANCHETTE);          // manchette
    ellipse(-8.f, 39.f, 5.5f, 10.f, PEAU, -25.f);     // pouce
    ellipse(9.f, 40.f, 19.f, 14.f, PEAU);             // paume
    rect(-5.f, 5.f, 10.f, 26.f, PEAU);                // index : tige
    ellipse(0.f, 5.f, 5.f, 5.f, PEAU);                // index : bout arrondi
    ellipse(11.f, 29.f, 5.5f, 5.5f, PEAU);            // doigt replie 1
    ellipse(20.5f, 31.f, 5.2f, 5.2f, PEAU);           // doigt replie 2
    ellipse(28.f, 35.f, 4.7f, 4.7f, PEAU);            // doigt replie 3

    // Details (par-dessus)
    detail(-2.5f, 4.f, 2.f, 16.f, sf::Color(255, 232, 210));   // reflet sur l'index
    detail(15.5f, 26.f, 1.5f, 8.f, sf::Color(190, 130, 100));  // separation doigts 1/2
    detail(24.2f, 28.f, 1.5f, 8.f, sf::Color(190, 130, 100));  // separation doigts 2/3
    detail(-3.f, 57.f, 24.f, 2.f, sf::Color(235, 245, 235, 200)); // liseré de la manchette

    // Cercle d'effet de clic
    ondeForme.setFillColor(sf::Color::Transparent);
    ondeForme.setOutlineThickness(2.f);
}

void Joueur::deplacer(sf::Vector2f position)
{
    positionMain = position;

    // Lissage de l'appui (la main se "tasse" un peu quand on clique)
    echelle += (echelleCible - echelle) * 0.4f;

    if (onde > 0.f)
        onde = std::max(0.f, onde - 0.07f);
}

void Joueur::definirClic(bool enfonce)
{
    if (enfonce && !clicEnCours)
        onde = 1.f;                       // debut d'un clic : on lance l'onde
    clicEnCours = enfonce;
    echelleCible = enfonce ? 0.88f : 1.f;
}

void Joueur::dessiner(sf::RenderWindow& window)
{
    // Onde de clic (sous la main)
    if (onde > 0.f)
    {
        float r = 6.f + (1.f - onde) * 18.f;
        ondeForme.setRadius(r);
        ondeForme.setOrigin({ r, r });
        ondeForme.setPosition(positionMain);
        ondeForme.setOutlineColor(sf::Color(255, 230, 120,
            static_cast<std::uint8_t>(onde * 220.f)));
        window.draw(ondeForme);
    }

    // La main : on la place au bout du doigt, puis on la "tasse" autour de ce point
    sf::RenderStates etats;
    etats.transform.translate(positionMain);
    etats.transform.scale({ echelle, echelle });

    for (const auto& s : contour)     window.draw(*s, etats);
    for (const auto& s : remplissage) window.draw(*s, etats);
    for (const auto& s : details)     window.draw(*s, etats);
}