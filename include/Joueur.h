#pragma once
#include <SFML/Graphics.hpp>
#include <memory>
#include <vector>

class Joueur
{
private:
    // La main est faite de formes en coordonnees LOCALES :
    // (0,0) = le bout du doigt = la pointe du curseur.
    std::vector<std::unique_ptr<sf::Shape>> contour;      // silhouette sombre
    std::vector<std::unique_ptr<sf::Shape>> remplissage;  // couleur de la peau, manchette
    std::vector<std::unique_ptr<sf::Shape>> details;      // petits traits

    sf::Vector2f positionMain;
    float echelle = 1.f;
    float echelleCible = 1.f;
    bool clicEnCours = false;

    // Petit cercle qui s'agrandit et s'efface a chaque clic
    float onde = 0.f;
    sf::CircleShape ondeForme;

public:
    Joueur();

    void deplacer(sf::Vector2f position);   // a appeler a chaque image
    void definirClic(bool enfonce);         // true tant que le bouton gauche est maintenu
    void dessiner(sf::RenderWindow& window);
};