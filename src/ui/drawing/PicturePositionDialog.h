#pragma once

#include "model/inline/PictureAnchor.h"

class QWidget;

std::optional<PictureAnchor> editPicturePosition(QWidget *parent, const PictureAnchor &current);
