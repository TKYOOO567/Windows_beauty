import {t} from './localization.js';

export const gaussianGlass = 'gaussian-glass';
export const gaussianGlassOption = () => [gaussianGlass,t('高斯模糊玻璃','Gaussian blur glass')];
export const componentTextScopes = ['almanac','performance','weather','todayTodo','pomodoro','countdown','moments',
  'organizer','dynamicIsland','radial','musicDesktop','notes'];
export const isTextColor = value => typeof value==='string' && /^#[0-9a-f]{6}$/i.test(value);
export const validOptionalTextColor = value => value===undefined || value==='' || isTextColor(value);

export function textColorSetting(scope,color,disabled=false) {
  const custom=isTextColor(color),id=scope+'-text-color';
  return `<div class="setting-row component-text-color"><label for="${id}">${t('文字颜色','Text color')}</label>
    <input type="color" id="${id}" data-component-text-color="${scope}" value="${custom?color:'#ffffff'}" ${disabled?'disabled':''}>
    <button type="button" class="component-text-color__reset" data-action="${scope}-textColorReset"
      aria-label="${t('恢复默认文字颜色','Restore default text color')}" ${disabled||!custom?'disabled':''}>${t('默认','Default')}</button></div>`;
}

export function syncTextColorSetting(root,scope,color,disabled=false) {
  const input=root.querySelector(`[data-component-text-color="${scope}"]`);
  if(!input)return;
  const custom=isTextColor(color);
  input.value=custom?color:'#ffffff';
  input.disabled=disabled;
  const reset=root.querySelector(`[data-action="${scope}-textColorReset"]`);
  if(reset)reset.disabled=disabled||!custom;
}
