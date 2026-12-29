#pragma once

#include <QString>

// What the computer is made of, for the System page and for the bar under
// Computer, so the two always agree
namespace ComputerInfo {

// The first value the kernel lists under that name, such as "model name"
QString processorField(const QString &name);

// Such as "AMD Ryzen 7 5800X3D 8-Core Processor", or nothing when unknown
QString processor();

// What programs can use, or 0 when unknown
double usableMemoryGiB();
// What is fitted, which is a little more, the system keeping some for itself
int installedMemoryGiB();

// Linux has no workgroups of its own, so this is the name Windows starts with
QString workgroup();

} // namespace ComputerInfo
