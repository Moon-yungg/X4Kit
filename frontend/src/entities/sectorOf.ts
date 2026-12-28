// The sector a macro stands for: a zone's name holds its sector's. As core/src/entities/universe.cpp sector_of, in the case mapdefaults.xml mostly has
export const sectorOf = (macro: string) => {
  const made = /^(.*)_zo_(c.*)_z\d+_macro$/i.exec(macro);  // the X4 Sector Creator's
  if (made) return `${made[1]}_SE_${made[2]}_macro`;
  const m = /cluster_(\w+?)_sector(\d+)_macro$/i.exec(macro);
  return m ? `Cluster_${m[1]}_Sector${m[2]}_macro` : macro;
};
